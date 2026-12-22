/* Shim for compiling LHa for UNIX's dhuf.c, shuf.c, maketbl.c and
 * maketree.c (src-research/lha-unix/src, copied next to this file by
 * ../build.sh) outside their program: the constants they use (from
 * lha_macro.h) and the globals/bit I/O that ref.c provides. */
#pragma once
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int boolean;
#define MIN(a, b) ((a) <= (b) ? (a) : (b))
#define THRESHOLD 3
#define MAXMATCH 256
#define LZHUFF1_DICBIT 12
#define LZHUFF3_DICBIT 13
#define MAX_DICBIT 16
#define N_CHAR (256 + 60 - THRESHOLD + 1)
#define TREESIZE_C (N_CHAR * 2)
#define TREESIZE_P (128 * 2)
#define TREESIZE (TREESIZE_C + TREESIZE_P)
#define ROOT_C 0
#define ROOT_P TREESIZE_C
#define USHRT_BIT 16
#define NP (MAX_DICBIT + 1)
#define NT (USHRT_BIT + 3)
#define NC (UCHAR_MAX + MAXMATCH + 2 - THRESHOLD)
#define PBIT 5
#define TBIT 5
#define CBIT 9
#define NPT 0x80
#define N1 286
#define N2 (2 * N1 - 1)
#define EXTRABITS 8
#define BUFBITS 16
#define LENFIELD 4
#define peekbits(n) (bitbuf >> (sizeof(bitbuf) * 8 - (n)))

extern unsigned short dicbit, maxmatch, bitbuf;
extern long decode_count;
extern unsigned int n_max;
extern unsigned short left[], right[];
extern unsigned char c_len[], pt_len[];
extern unsigned short c_table[], pt_table[], c_code[], pt_code[];

void fillbuf(unsigned char n);
unsigned short getbits(unsigned char n);
void init_getbits(void);
void putcode(unsigned char n, unsigned short x);
void putbits(unsigned char n, unsigned short x);
void init_putbits(void);
void init_code_cache(void);
void error(const char *fmt, ...);
void fatal_error(const char *fmt, ...);
short make_tree(int nchar, unsigned short *freq, unsigned char *bitlen,
		unsigned short *code);
void make_table(short nchar, unsigned char bitlen[], short tablebits,
		unsigned short table[]);
void start_c_dyn(void);
void decode_start_dyn(void);
unsigned short decode_c_dyn(void);
unsigned short decode_p_dyn(void);
void decode_start_st0(void);
unsigned short decode_c_st0(void);
unsigned short decode_p_st0(void);
void decode_start_fix(void);
void encode_start_fix(void);
void encode_p_st0(unsigned short j);
void output_dyn(unsigned int code, unsigned int pos);
void encode_end_dyn(void);
