package locker

import (
	"errors"
	"strings"
	"testing"
)

func TestParseHTTPRequestHandlesPipelinedRequests(t *testing.T) {
	data := []byte("PUT /easo/locker?cmd=put HTTP/1.1\r\nContent-Length: 4\r\n\r\nghosGET /healthz HTTP/1.1\r\n\r\n")

	req, rest, ok, err := parseHTTPRequest(data, 1024)
	if err != nil || !ok {
		t.Fatalf("first request: ok=%v err=%v", ok, err)
	}
	if req.method != "PUT" || req.path != "/easo/locker?cmd=put" || string(req.body) != "ghos" {
		t.Fatalf("first request: %s %s body=%q", req.method, req.path, req.body)
	}

	req, rest, ok, err = parseHTTPRequest(rest, 1024)
	if err != nil || !ok || len(rest) != 0 {
		t.Fatalf("second request: ok=%v rest=%d err=%v", ok, len(rest), err)
	}
	if req.method != "GET" || req.path != "/healthz" {
		t.Fatalf("second request: %s %s", req.method, req.path)
	}
}

func TestParseHTTPRequestWaitsForBody(t *testing.T) {
	data := []byte("PUT / HTTP/1.1\r\nContent-Length: 10\r\n\r\nabc")

	if _, _, ok, err := parseHTTPRequest(data, 1024); ok || err != nil {
		t.Fatalf("ok=%v err=%v, want an incomplete request", ok, err)
	}
}

func TestParseHTTPRequestRejectsInvalidRequests(t *testing.T) {
	cases := []struct {
		name string
		data string
		want error
	}{
		{"negative length", "PUT / HTTP/1.1\r\nContent-Length: -1\r\n\r\n", errBadContentLength},
		{"overflowing length", "PUT / HTTP/1.1\r\nContent-Length: 99999999999999999999\r\n\r\n", errBadContentLength},
		{"oversized body", "PUT / HTTP/1.1\r\nContent-Length: 2048\r\n\r\n", errBodyTooLarge},
		{"malformed request line", "GARBAGE\r\n\r\n", errBadRequestLine},
		{"oversized headers", "GET / HTTP/1.1\r\nX-Pad: " + strings.Repeat("a", maxHeaderBytes) + "\r\n\r\n", errHeadersTooLarge},
		{"unterminated headers", strings.Repeat("a", maxHeaderBytes+1), errHeadersTooLarge},
	}

	for _, tc := range cases {
		if _, _, _, err := parseHTTPRequest([]byte(tc.data), 1024); !errors.Is(err, tc.want) {
			t.Errorf("%s: err=%v, want %v", tc.name, err, tc.want)
		}
	}
}
