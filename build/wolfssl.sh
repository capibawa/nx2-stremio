# wolfssl.sh: TLS, out/wolfssl/: wolfSSL 5.9.6, with the options of Alpine's wolfssl-jni (which is at 5.9.4) and the processor's instructions, and the C code of
# Java's side of it, libwolfssljni.so (the Java code: corejava.sh). test/wolfssl.c compares Alpine's library and this one
set -eE -o pipefail; S=$PWD/out/downloads/wolfssl-5.9.6-stable O=$PWD/out/wolfssl B=/tmp/wolfssl; rm -rf $O $B; mkdir -p $O/wolfssl $B
# What its configure makes of --enable-armasm --enable-jni --enable-curve25519 --enable-ed25519 --enable-ed25519-stream --enable-scrypt --enable-keygen --enable-wolfssh
# --enable-aescbc-length-checks --enable-base64encode --enable-reproducible-build --enable-session-cache-ref --disable-oldtls --disable-crypttests. That needs autotools and takes
# longer than all the rest. Session-cache-ref: Java keeps wolfSSL_get_session()'s pointer longer than the connection it came from
OPTIONS="ATOMIC_USER ECC_MIN_KEY_SZ=224 ECC_SHAMIR ECC_TIMING_RESISTANT ERROR_QUEUE_PER_THREAD GCM_TABLE_4BIT HAVE_AESGCM HAVE_ALPN HAVE_CHACHA HAVE_CRL HAVE_CRL_MONITOR HAVE_CTS
HAVE_CURVE25519 HAVE_C___ATOMIC=1 HAVE_DH HAVE_DH_DEFAULT_PARAMS HAVE_ECC HAVE_ED25519 HAVE_ENCRYPT_THEN_MAC HAVE_EXTENDED_MASTER HAVE_EX_DATA HAVE_FFDHE_2048
HAVE_GETPID=1 HAVE_HASHDRBG HAVE_HKDF HAVE_LIMITS_H=1 HAVE_MAX_FRAGMENT HAVE_OCSP HAVE_PK_CALLBACKS HAVE_POLY1305 HAVE_REPRODUCIBLE_BUILD HAVE_SCRYPT
HAVE_SERVER_RENEGOTIATION_INFO HAVE_SNI HAVE_SUPPORTED_CURVES HAVE_SYS_TIME_H=1 HAVE_SYS_UN_H=1 HAVE_THREAD_LS HAVE_TLS_EXTENSIONS HAVE_TRUNCATED_HMAC HAVE_TRUSTED_CA
HAVE___UINT128_T=1 KEEP_PEER_CERT NO_CRYPT_TEST NO_DES3 NO_DES3_TLS_SUITES NO_DO178 NO_DSA NO_ERROR_QUEUE NO_MD4 NO_MD5 NO_OLD_TLS NO_RC4 OPENSSL_ALL OPENSSL_EXTRA
PERSIST_CERT_CACHE PERSIST_SESSION_CACHE SESSION_CERTS TFM_TIMING_RESISTANT WC_NO_ASYNC_THREADING WC_RNG_AUTOFORK WC_RSA_BLINDING WC_RSA_NO_PADDING WC_RSA_PSS
WOLFSSL_AARCH64_BUILD WOLFSSL_AARCH64_NO_SQRDMLSH WOLFSSL_AES_CBC_LENGTH_CHECKS WOLFSSL_AES_DIRECT WOLFSSL_ALT_CERT_CHAINS WOLFSSL_ALT_NAMES WOLFSSL_ALWAYS_KEEP_SNI
WOLFSSL_ALWAYS_VERIFY_CB WOLFSSL_ARMASM WOLFSSL_ASN_PRINT WOLFSSL_ASN_TEMPLATE WOLFSSL_BASE64_ENCODE WOLFSSL_CERT_EXT WOLFSSL_CERT_GEN WOLFSSL_CERT_NAME_ALL
WOLFSSL_CERT_REQ WOLFSSL_DRBG_SHA512 WOLFSSL_DTLS WOLFSSL_DTLS13 WOLFSSL_DTLS_CH_FRAG WOLFSSL_DTLS_DROP_STATS WOLFSSL_DTLS_MTU WOLFSSL_ED25519_STREAMING_VERIFY
WOLFSSL_EITHER_SIDE WOLFSSL_ENCRYPTED_KEYS WOLFSSL_ERROR_CODE_OPENSSL WOLFSSL_HAVE_ASSERT_H WOLFSSL_HAVE_ATOMIC_H WOLFSSL_HAVE_MLKEM WOLFSSL_JNI WOLFSSL_KEY_GEN
WOLFSSL_PQC_HYBRIDS WOLFSSL_PSS_LONG_SALT WOLFSSL_PUBLIC_MP WOLFSSL_SEND_HRR_COOKIE WOLFSSL_SESSION_CACHE_REF WOLFSSL_SHA224 WOLFSSL_SHA3 WOLFSSL_SHA384 WOLFSSL_SHA512
WOLFSSL_SHAKE128 WOLFSSL_SHAKE256 WOLFSSL_SP_ARM64 WOLFSSL_SP_MATH_ALL WOLFSSL_SYS_CA_CERTS WOLFSSL_TICKET_HAVE_ID WOLFSSL_TLS13 WOLFSSL_TLS13_MIDDLEBOX_COMPAT
WOLFSSL_TLS_NO_MLKEM_STANDALONE WOLFSSL_USE_ALIGN WOLFSSL_W64_WRAPPER WOLFSSL_WOLFSSH"
{ echo '#ifndef WOLFSSL_OPTIONS_H'; echo '#define WOLFSSL_OPTIONS_H'; for o in $OPTIONS; do printf '#undef %s\n#define %s\n' ${o%%=*} "${o/=/ }"; done; echo '#endif'; } > $O/wolfssl/options.h
# what the console's system has
SYSTEM="HAVE_ACCEPT4 HAVE_ATEXIT HAVE_ERRNO_H HAVE_GETADDRINFO HAVE_GETRANDOM HAVE_GMTIME_R HAVE_ISASCII HAVE_NETDB_H HAVE_PTHREAD HAVE_SNPRINTF HAVE_STRINGS_H HAVE_STRING_H
HAVE_SYS_IOCTL_H HAVE_UINTPTR_T HAVE_VISIBILITY SIZEOF_LONG=8 SIZEOF_LONG_LONG=8 SIZEOF_TIME_T=8 TLS=_Thread_local"
cd $S; ls src/{crl,dtls,dtls13,internal,keys,ocsp,ssl,tls,tls13,wolfio}.c wolfcrypt/src/{aes,asn,chacha,chacha20_poly1305,coding,cpuid,curve25519,dh,ecc,ed25519,error}.c \
 wolfcrypt/src/{fe_low_mem,ge_low_mem,ge_operations,hash,hmac,kdf,logging,memory,pkcs12,poly1305,pwdbased,random,rsa,sha,sha256,sha3,sha512,signature,sp_int}.c \
 wolfcrypt/src/{wc_encrypt,wc_mlkem,wc_mlkem_poly,wc_port,wolfmath}.c wolfcrypt/src/port/arm/armv8-{aes-asm,chacha-asm,curve25519,mlkem-asm,poly1305-asm,sha1-asm,sha256-asm,sha3-asm,sha512-asm}.S |
	xargs -P$(nproc) -I{} bash -c 'o=${1##*/}; exec bash /w/build/cc64.sh -O2 -fPIC -fwrapv -fvisibility=hidden -ffunction-sections -fdata-sections -fstack-clash-protection --param=ssp-buffer-size=1 -mcpu=generic+crypto \
		-mstrict-align -w -DBUILDING_WOLFSSL -DNDEBUG $2 -include $3/wolfssl/options.h -I. -c -o $4/${o%.*}.o $1' _ {} "$(printf -- '-D%s ' $SYSTEM)" $O $B
llvm-ar rcD $O/objects.a $B/*.o   # for the image, which gets only a part (start.sh)
cd /w; bash build/cc64.sh -shared -Wl,--as-needed,-soname,libwolfssl.so.47 -o $O/libwolfssl.so.47 -Wl,--whole-archive $O/objects.a -Wl,--no-whole-archive
J=projects/art_standalone; R=$J/external/wolfssljni
D='-D__ANDROID__ -DHAVE_FFDHE_2048 -DWOLFSSL_TLS13 -DHAVE_TLS_EXTENSIONS -DHAVE_SUPPORTED_CURVES -DTFM_TIMING_RESISTANT -DECC_TIMING_RESISTANT -DWC_RSA_BLINDING -DHAVE_AESGCM -DWOLFSSL_SHA512 -DWOLFSSL_SHA384 -DHAVE_HKDF -DNO_DSA -DHAVE_ECC -DTFM_ECC256 -DECC_SHAMIR -DWC_RSA_PSS -DWOLFSSL_BASE64_ENCODE -DNO_RC4 -DWOLFSSL_SHA224 -DWOLFSSL_SHA3 -DHAVE_POLY1305 -DHAVE_ONE_TIME_AUTH -DHAVE_CHACHA -DHAVE_HASHDRBG -DHAVE_TLS_EXTENSIONS -DHAVE_SUPPORTED_CURVES -DHAVE_EXTENDED_MASTER -DHAVE_SNI -DHAVE_ALPN -DWOLFSSL_JNI -DWOLFSSL_DTLS -DOPENSSL_EXTRA -DOPENSSL_ALL -DHAVE_EX_DATA -DHAVE_CRL -DHAVE_OCSP -DHAVE_CRL_MONITOR -DPERSIST_SESSION_CACHE -DPERSIST_CERT_CACHE -DATOMIC_USER -DHAVE_PK_CALLBACKS -DWOLFSSL_CERT_EXT -DWOLFSSL_CERT_GEN -DHAVE_ENCRYPT_THEN_MAC -DNO_MD4 -DWOLFSSL_ENCRYPTED_KEYS -DNO_DES3 -DKEEP_PEER_CERT -DSESSION_CERTS -DHAVE_SESSION_TICKET -DSIZEOF_LONG=4 -DSIZEOF_LONG_LONG=8 -Os -fomit-frame-pointer'
bash build/cc64.sh $D -Wall -fPIC -shared -Wl,-soname,libwolfssljni.so -Wl,-rpath,'${ORIGIN}' -I$R/native -I$O -I$S -I$J/libnativehelper/include/nativehelper -I$J/libnativehelper/include_jni \
 -o $O/libwolfssljni.so $R/native/*.c -L$O -l:libwolfssl.so.47
ls -la $O/libwolfssljni.so
