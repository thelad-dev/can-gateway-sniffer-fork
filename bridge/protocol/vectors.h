/*
 * Example messages, checked by the firmware test (C) and by the portal test,
 * which reads the VECTOR lines from this file. The IDs are made up.
 */
#define VECTOR(name, hex) static const char name[] = hex;

/* seq 7: simulated, firmware 1.2.3, 500000 bit/s, boot 0x11223344, 16 IDs, 100/s, 200/s, 300 s */
VECTOR(VEC_INFO, "01010700" "01" "010203" "20a10700" "44332211" "10" "6400" "c800" "2c01")

/* seq 8: base 0x100000005 us, 1000 sent before, 3 dropped;
 * 0x123 [2] aabb at +0, 0x1abcde01 [1] 7f at +300 sent by the bridge, 0x7ff remote [4] at +65535 */
VECTOR(VEC_FRAMES, "01020800" "0500000001000000" "e8030000" "03000000"
       "02" "0000" "2301" "aabb"
       "51" "2c01" "01debc1a" "7f"
       "24" "ffff" "ff07")

/* seq 9: write enabled, last lock expired, bus passive, tec 1, rec 130, 2 IDs, 59000 ms,
 * rx 5000, sent 4990, dropped 10, overruns 1, tx ok 12, tx err 2 */
VECTOR(VEC_STATUS, "01030900" "01" "02" "02" "01" "82" "02" "78e60000" "88130000" "7e130000"
       "0a000000" "01000000" "0c000000" "02000000")

/* seq 10: answer to SEND with seq 513, ID not allowed */
VECTOR(VEC_RESULT, "01040a00" "0102" "86" "02")

VECTOR(VEC_HELLO, "01810100")
VECTOR(VEC_KEEPALIVE, "01820200")
/* 0x123 with 10/s, 0x1abcde01 (29 bit) with 1/s */
VECTOR(VEC_ALLOW, "01830300" "23010000" "0a00" "01debc9a" "0100")
/* 60 s, also on a silent bus */
VECTOR(VEC_ARM, "01840400" "3c00" "01")
VECTOR(VEC_LOCK, "01850500")
/* 0x123 [3] 010203 */
VECTOR(VEC_SEND, "01860600" "03" "23010000" "010203")
