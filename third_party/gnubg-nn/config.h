/* config.h for building the gnubg-nn evaluator with MSVC (FIBS Master). */
#pragma once
#define HAVE_CONFIG_H 1
#define VERSION_GNUBG_NN "0.17"
#ifdef _MSC_VER
#pragma warning(disable : 4244 4267 4305 4018 4996 4100 4127 4456 4457 4459 4701 4703 4146 4554 4706 4090 4013 4028 4047 4024 4113 4057 4131 4189 4245 4389 4505)
#define _CRT_SECURE_NO_WARNINGS 1
#endif
/* MSVC has no variable-length arrays: fixed upper bounds for the network sizes
   (the GNU Backgammon 1.01 nets have at most 250 inputs and 128 hidden nodes). */
#define NN_MAX_HIDDEN 512
#define NN_MAX_INPUT 1024
#ifndef __cplusplus
#define inline __inline
#endif

