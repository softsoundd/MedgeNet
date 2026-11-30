package fesl

import (
	"path/filepath"
	"testing"

	"medgenet-prototype/mlog"
)

func TestListCountClampsClientCounts(t *testing.T) {
	params := map[string]string{"negative.[]": "-1", "huge.[]": "1000000", "valid.[]": "2", "a": "1"}
	want := map[string]int{"negative.[]": 0, "huge.[]": len(params), "valid.[]": 2, "missing.[]": 0}

	for key, expected := range want {
		if got := listCount(params, key); got != expected {
			t.Errorf("listCount(%q) = %d, want %d", key, got, expected)
		}
	}
}

func TestParseListsIgnoreNegativeCounts(t *testing.T) {
	params := map[string]string{"keys.[]": "-1", "owners.[]": "-1"}

	if keys := parseKeyList(params, "keys"); len(keys) != 0 {
		t.Errorf("parseKeyList() = %v, want none", keys)
	}
	if owners := parseOwnerList(params); len(owners) != 0 {
		t.Errorf("parseOwnerList() = %v, want none", owners)
	}
}

// The DLC version sends exactly these filters.
var dlcFilters = []string{"entitlementTag", "MirrorsEdge_TimeTrialDLC1", "global", "0", "status", "ACTIVE", "productId", "DR:110843700"}

func TestNuGetEntitlementCountReportsDLC(t *testing.T) {
	cases := []struct {
		name      string
		accountID int64
		filters   []string
		want      string
	}{
		{"DLC filters", 7, dlcFilters, "1"},
		{"logged out", 0, dlcFilters, "0"},
		{"tag only", 7, []string{"entitlementTag", "MirrorsEdge_TimeTrialDLC1"}, "1"},
		{"product only", 7, []string{"productId", "DR:110843700"}, "1"},
		{"no filters", 7, nil, "0"},
		{"other tag", 7, []string{"entitlementTag", "MirrorsEdge_Other"}, "0"},
		{"other product", 7, []string{"entitlementTag", "MirrorsEdge_TimeTrialDLC1", "productId", "DR:1"}, "0"},
		{"other status", 7, []string{"entitlementTag", "MirrorsEdge_TimeTrialDLC1", "status", "DISABLED"}, "0"},
	}

	s := testSession(t)
	for _, tc := range cases {
		s.accountID = tc.accountID
		got := reply(t, s, append([]string{"TXN", "NuGetEntitlementCount"}, tc.filters...)...)
		if got["entitlementCount"] != tc.want {
			t.Errorf("%s: entitlementCount=%q, want %q", tc.name, got["entitlementCount"], tc.want)
		}
	}
}

func TestNuGetEntitlementsListsDLC(t *testing.T) {
	s := testSession(t)
	s.accountID = 7
	got := reply(t, s, append([]string{"TXN", "NuGetEntitlements"}, dlcFilters...)...)
	want := map[string]string{
		"entitlements.[]":               "1",
		"entitlements.0.entitlementTag": "MirrorsEdge_TimeTrialDLC1",
		"entitlements.0.productId":      "DR:110843700",
		"entitlements.0.status":         "ACTIVE",
		"entitlements.0.userId":         "7",
	}
	for key, value := range want {
		if got[key] != value {
			t.Errorf("%s=%q, want %q", key, got[key], value)
		}
	}

	if got := reply(t, s, "TXN", "NuGetEntitlements"); got["entitlements.[]"] != "0" {
		t.Errorf("no filters: entitlements.[]=%q, want 0", got["entitlements.[]"])
	}
}

func TestNuEntitleUserAcceptsAnyCode(t *testing.T) {
	s := testSession(t)
	s.accountID = 7
	got := reply(t, s, "TXN", "NuEntitleUser", "key", "ABCD-EFGH-IJKL", "productId", "DR:110843700")
	if _, failed := got["errorCode"]; failed || got["TXN"] != "NuEntitleUser" {
		t.Errorf("reply = %v, want TXN=NuEntitleUser without an errorCode", got)
	}
}

func TestGoodbyeGetsNoReply(t *testing.T) {
	s := testSession(t)
	data, err := s.dispatch(Packet{Type: "fsys", ID: 1, Params: kvs("TXN", "Goodbye", "reason", "GOODBYE_CLIENT_NORMAL")})
	if err != nil || len(data) != 0 {
		t.Errorf("dispatch() = %d bytes, err %v, want no reply", len(data), err)
	}
}

func testSession(t *testing.T) *Session {
	t.Helper()
	log, err := mlog.New(filepath.Join(t.TempDir(), "fesl.log"))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = log.Close() })
	return &Session{addr: "test", server: &Server{log: log}}
}

func reply(t *testing.T, s *Session, params ...string) map[string]string {
	t.Helper()
	data, err := s.dispatch(Packet{Type: "acct", ID: 1, Params: kvs(params...)})
	if err != nil {
		t.Fatalf("dispatch(%v): %v", params, err)
	}
	pkt, _, complete, err := Decode(data)
	if err != nil || !complete {
		t.Fatalf("Decode() complete=%v err=%v", complete, err)
	}
	return ParamsMap(pkt.Params)
}
