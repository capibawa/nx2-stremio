/* AES-GCM records as TLS has them, through the calls both libraries export: speed, and whether each decrypts what the other encrypted (argument 1: file to write or read) */
#include <stdio.h>
#include <string.h>
#include <time.h>
struct Aes;
struct Aes *wc_AesNew(void *heap, int dev, int *res);
int wc_AesGcmSetKey(struct Aes *, const unsigned char *, unsigned);
int wc_AesGcmEncrypt(struct Aes *, unsigned char *, const unsigned char *, unsigned, const unsigned char *, unsigned, unsigned char *, unsigned, const unsigned char *, unsigned);
int wc_AesGcmDecrypt(struct Aes *, unsigned char *, const unsigned char *, unsigned, const unsigned char *, unsigned, const unsigned char *, unsigned, const unsigned char *, unsigned);
static unsigned char in[16400], out[16400], back[16400], key[32], iv[12], tag[16], aad[13];
int main(int n, char **a)
{
	int r, bad = 0; struct Aes *aes = wc_AesNew(0, -2, &r); struct timespec s, e; FILE *f = fopen(a[1], a[2][0] == 'w' ? "w" : "r");
	for (unsigned i = 0; i < sizeof(in); i++) in[i] = i * 7 + (i >> 8);
	for (unsigned i = 0; i < 32; i++) key[i] = i * 11;
	for (int k = 16; k <= 32; k += 16) {
		wc_AesGcmSetKey(aes, key, k);
		for (int len = 1; len <= 16400; len += len < 300 ? 1 : 997) {
			iv[0] = len;
			if (a[2][0] == 'w') { r = wc_AesGcmEncrypt(aes, out, in, len, iv, 12, tag, 16, aad, len % 13); if (r) bad++; fwrite(out, 1, len, f); fwrite(tag, 1, 16, f); }
			else { fread(out, 1, len, f); fread(tag, 1, 16, f); }
			r = wc_AesGcmDecrypt(aes, back, out, len, iv, 12, tag, 16, aad, len % 13);
			if (r || memcmp(back, in, len)) bad++;
			tag[3] ^= 1; if (!wc_AesGcmDecrypt(aes, back, out, len, iv, 12, tag, 16, aad, len % 13)) bad++;
		}
	}
	wc_AesGcmEncrypt(aes, out, in, 16384, iv, 12, tag, 16, aad, 13);
	clock_gettime(CLOCK_MONOTONIC, &s);
	for (int i = 0; i < 300; i++) if (wc_AesGcmDecrypt(aes, back, out, 16384, iv, 12, tag, 16, aad, 13)) bad++;
	clock_gettime(CLOCK_MONOTONIC, &e);
	double t = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) / 1e9; fclose(f);
	printf("%d wrong, %.1f MB/s\n", bad, 300 * 16384 / t / 1e6); return bad;
}
