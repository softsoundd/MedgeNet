package mlog

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// A line is in the file as soon as Write returns (before any sync), and Close may be called twice.
func TestWriteReachesTheFileAtOnce(t *testing.T) {
	log, err := New(filepath.Join(t.TempDir(), "test.log"))
	if err != nil {
		t.Fatal(err)
	}
	log.Write("TEST", "first line")
	data, err := os.ReadFile(log.Path())
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(data), "[TEST] first line") {
		t.Fatalf("the line is not in the file before the sync: %q", data)
	}
	if err := log.Close(); err != nil {
		t.Fatal(err)
	}
	if err := log.Close(); err != nil {
		t.Fatalf("second Close: %v", err)
	}
	log.Write("TEST", "after close") // ignored, no panic
}
