package fesl

import "testing"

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
