package fesl

import (
	"encoding/binary"
	"testing"
)

func TestEncodeDecodeRoundTrip(t *testing.T) {
	data := Encode("acct", 0xC0000001, kvs("TXN", "NuLogin", "nuid", "player"))

	pkt, rest, complete, err := Decode(data)
	if err != nil || !complete || len(rest) != 0 {
		t.Fatalf("Decode() complete=%v rest=%d err=%v", complete, len(rest), err)
	}
	if pkt.Type != "acct" || pkt.ID != 0xC0000001 {
		t.Fatalf("Decode() type=%q id=0x%08x", pkt.Type, pkt.ID)
	}
	params := ParamsMap(pkt.Params)
	if params["TXN"] != "NuLogin" || params["nuid"] != "player" {
		t.Fatalf("Decode() params=%v", params)
	}
}

func TestDecodeWaitsForCompletePacket(t *testing.T) {
	data := Encode("acct", 1, kvs("TXN", "NuLogin"))

	_, rest, complete, err := Decode(data[:len(data)-1])
	if err != nil || complete || len(rest) != len(data)-1 {
		t.Fatalf("Decode() complete=%v rest=%d err=%v", complete, len(rest), err)
	}
}

func TestDecodeRejectsInvalidLengths(t *testing.T) {
	for _, length := range []uint32{HeaderLen - 1, maxPacketLen + 1, 0xFFFFFFFF} {
		header := make([]byte, HeaderLen)
		copy(header, "acct")
		binary.BigEndian.PutUint32(header[8:12], length)

		if _, _, _, err := Decode(header); err == nil {
			t.Errorf("Decode() accepted length %d", length)
		}
	}
}
