package mlog

import (
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"time"
)

const (
	maxLogFiles        = 10
	logTimestampLayout = "20060102_150405"
	// syncInterval: how often the log file is flushed to disk. Every line is written to the file at once, so the
	// operating system keeps it if the server crashes; only a power cut or a system crash can lose the last second.
	// Syncing on every line made each line wait for the disk while holding the logger's lock, so every connection
	// that logs waited for the others' lines (simultaneous logins finished together, seconds late).
	syncInterval = time.Second
)

type Logger struct {
	mu       sync.Mutex
	file     *os.File
	path     string
	dirty    bool // lines written since the last sync
	stop     chan struct{}
	stopOnce sync.Once
	done     chan struct{}
}

func New(path string) (*Logger, error) {
	dir := filepath.Dir(path)
	if dir != "." {
		if err := os.MkdirAll(dir, 0755); err != nil {
			return nil, err
		}
	}

	ext := filepath.Ext(path)
	base := path[:len(path)-len(ext)]
	if ext == "" {
		ext = ".log"
	}
	actual := fmt.Sprintf("%s_%s%s", base, time.Now().Format(logTimestampLayout), ext)
	f, err := os.OpenFile(actual, os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0644)
	if err != nil {
		return nil, err
	}

	l := &Logger{file: f, path: actual, stop: make(chan struct{}), done: make(chan struct{})}
	go l.syncLoop()
	l.Write("INIT", "Log file: "+actual)
	cleanupOldLogs(base, ext, actual, maxLogFiles)
	return l, nil
}

type generatedLog struct {
	path      string
	timestamp time.Time
}

func cleanupOldLogs(base string, ext string, current string, keep int) {
	if keep < 1 {
		return
	}

	dir := filepath.Dir(base)
	entries, err := os.ReadDir(dir)
	if err != nil {
		return
	}

	prefix := filepath.Base(base) + "_"
	logs := make([]generatedLog, 0, len(entries))
	for _, entry := range entries {
		if entry.IsDir() {
			continue
		}

		name := entry.Name()
		if !strings.HasPrefix(name, prefix) || !strings.HasSuffix(name, ext) {
			continue
		}

		stamp := strings.TrimSuffix(strings.TrimPrefix(name, prefix), ext)
		timestamp, err := time.Parse(logTimestampLayout, stamp)
		if err != nil {
			continue
		}

		logs = append(logs, generatedLog{
			path:      filepath.Join(dir, name),
			timestamp: timestamp,
		})
	}

	sort.Slice(logs, func(i int, j int) bool {
		return logs[i].timestamp.After(logs[j].timestamp)
	})
	if len(logs) <= keep {
		return
	}

	current = filepath.Clean(current)
	for _, log := range logs[keep:] {
		if filepath.Clean(log.path) == current {
			continue
		}
		_ = os.Remove(log.path)
	}
}

func (l *Logger) Path() string {
	return l.path
}

// Close stops the periodic sync, syncs what is left and closes the file.
func (l *Logger) Close() error {
	if l.stop != nil {
		l.stopOnce.Do(func() { close(l.stop) })
		<-l.done
	}
	l.mu.Lock()
	defer l.mu.Unlock()
	if l.file == nil {
		return nil
	}
	_ = l.file.Sync()
	err := l.file.Close()
	l.file = nil
	return err
}

func (l *Logger) Write(tag string, msg string) {
	line := fmt.Sprintf("[%s] [%s] %s", time.Now().Format("15:04:05.000"), tag, msg)
	l.mu.Lock()
	defer l.mu.Unlock()
	fmt.Println(line)
	if l.file != nil {
		_, _ = l.file.WriteString(line + "\n")
		l.dirty = true
	}
}

// syncLoop flushes the file to disk every syncInterval while lines come, until Close.
func (l *Logger) syncLoop() {
	defer close(l.done)
	ticker := time.NewTicker(syncInterval)
	defer ticker.Stop()
	for {
		select {
		case <-l.stop:
			return
		case <-ticker.C:
			l.flush()
		}
	}
}

// flush syncs the file if lines were written since the last sync. The disk is waited for outside the lock, so lines
// keep being written meanwhile; Close waits for this loop to end before it closes the file.
func (l *Logger) flush() {
	l.mu.Lock()
	file, dirty := l.file, l.dirty
	l.dirty = false
	l.mu.Unlock()
	if file != nil && dirty {
		_ = file.Sync()
	}
}
