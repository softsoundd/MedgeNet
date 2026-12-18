package storage

import (
	"bytes"
	"crypto/hmac"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"testing"
)

// oldPBKDF2SHA256 is the implementation before the HMAC was reused (a new HMAC for every iteration): the reference the
// current one must match byte for byte, so the hashes already stored still verify.
func oldPBKDF2SHA256(password []byte, salt []byte, iterations int, keyLen int) []byte {
	prf := func(key []byte, data []byte) []byte {
		mac := hmac.New(sha256.New, key)
		mac.Write(data)
		return mac.Sum(nil)
	}
	hLen := sha256.Size
	numBlocks := (keyLen + hLen - 1) / hLen
	var out []byte
	for block := 1; block <= numBlocks; block++ {
		u := prf(password, append(append([]byte{}, salt...), byte(block>>24), byte(block>>16), byte(block>>8), byte(block)))
		t := make([]byte, len(u))
		copy(t, u)
		for i := 1; i < iterations; i++ {
			u = prf(password, u)
			for j := range t {
				t[j] ^= u[j]
			}
		}
		out = append(out, t...)
	}
	return out[:keyLen]
}

func TestPBKDF2MatchesTheOldImplementation(t *testing.T) {
	for _, password := range []string{"", "secret12", "a much longer password than one SHA-256 block of sixty-four bytes!!"} {
		for _, salt := range []string{"", "salt", "0123456789abcdef"} {
			for _, iterations := range []int{1, 2, 1000} {
				for _, keyLen := range []int{16, 32, 33, 64} {
					got := pbkdf2SHA256([]byte(password), []byte(salt), iterations, keyLen)
					want := oldPBKDF2SHA256([]byte(password), []byte(salt), iterations, keyLen)
					if !bytes.Equal(got, want) {
						t.Fatalf("password %q salt %q iterations %d length %d: %x, the old one %x",
							password, salt, iterations, keyLen, got, want)
					}
				}
			}
		}
	}
}

// RFC 7914, section 11: PBKDF2-HMAC-SHA256 (P="passwd", S="salt", c=1, dkLen=64).
func TestPBKDF2KnownVector(t *testing.T) {
	want, _ := hex.DecodeString("55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc" +
		"49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783")
	if got := pbkdf2SHA256([]byte("passwd"), []byte("salt"), 1, 64); !bytes.Equal(got, want) {
		t.Fatalf("got %x", got)
	}
}

// A hash stored by the old implementation (the stored format, with the server's iterations) still verifies.
func TestStoredHashStillVerifies(t *testing.T) {
	salt := []byte("0123456789abcdef")
	stored := fmt.Sprintf("%s$%d$%s$%s", passwordScheme, passwordIterations, hex.EncodeToString(salt),
		hex.EncodeToString(oldPBKDF2SHA256([]byte("secret12"), salt, passwordIterations, 32)))
	if !verifyPassword("secret12", stored) {
		t.Fatal("the right password does not verify against an old hash")
	}
	if verifyPassword("secret13", stored) {
		t.Fatal("a wrong password verifies")
	}
	if !verifyPassword("secret12", hashPassword("secret12")) {
		t.Fatal("a new hash does not verify")
	}
}
