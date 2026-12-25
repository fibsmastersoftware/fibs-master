/*
 * bearoff1.c - one-sided bear-off table for gnubg-nn, computed at start-up.
 *
 * The original build generates this table into a source file with makebear.cc;
 * this computes the same thing (BearOff() and calc() from makebear.cc by Joseph
 * Heled, GPL) in about a second when the engine loads, and provides
 * getBearoffProbs() / getBearoff() as eval.c does with LOADED_BO.
 * Adapted for FIBS Master.
 */
#include "config.h"

#include <string.h>

#include "eval.h"
#include "positionid.h"

struct B {
  unsigned int len;
  unsigned int start;
  float p[32];
};

static unsigned short ausRolls[54264], aaProb[54264][32];
static int computed = 0;

static void BearOff(int const nId) {
  int i, iBest, iMode, j, anRoll[2], anBoard[2][25], anBoardTemp[2][25], aProb[32];
  movelist ml;
  unsigned short us;

  PositionFromBearoff(anBoard[1], nId);
  for (i = 0; i < 32; i++) aProb[i] = 0;
  for (i = 6; i < 25; i++) anBoard[1][i] = 0;
  for (i = 0; i < 25; i++) anBoard[0][i] = 0;

  for (anRoll[0] = 1; anRoll[0] <= 6; anRoll[0]++)
    for (anRoll[1] = 1; anRoll[1] <= anRoll[0]; anRoll[1]++) {
      GenerateMoves(&ml, anBoard, anRoll[0], anRoll[1]);
      us = 0xFFFF;
      iBest = -1;
      for (i = 0; i < ml.cMoves; i++) {
        PositionFromKey(anBoardTemp, ml.amMoves[i].auch);
        j = PositionBearoff(anBoardTemp[1]);
        if (ausRolls[j] < us) {
          iBest = j;
          us = ausRolls[j];
        }
      }
      if (anRoll[0] == anRoll[1])
        for (i = 0; i < 31; i++) aProb[i + 1] += aaProb[iBest][i];
      else
        for (i = 0; i < 31; i++) aProb[i + 1] += (aaProb[iBest][i] << 1);
    }

  for (i = 0, j = 0, iMode = 0; i < 32; i++) {
    j += (aaProb[nId][i] = (unsigned short)((aProb[i] + 18) / 36));
    if (aaProb[nId][i] > aaProb[nId][iMode]) iMode = i;
  }
  aaProb[nId][iMode] -= (unsigned short)(j - 0xFFFF);
  for (j = 0, i = 1; i < 32; i++) j += i * aProb[i];
  ausRolls[nId] = (unsigned short)(j / 2359);
}

void ComputeBearoff1(void) {
  int i;
  if (computed) return;
  aaProb[0][0] = 0xFFFF;
  for (i = 1; i < 32; i++) aaProb[0][i] = 0;
  ausRolls[0] = 0;
  for (i = 1; i < 54264; i++) BearOff(i);
  computed = 1;
}

void getBearoffProbs(unsigned int n, int p[32]) {
  int i;
  for (i = 0; i < 32; ++i) p[i] = aaProb[n][i];
}

void getBearoff(unsigned int n, struct B* b) {
  int prob[32], i;
  getBearoffProbs(n, prob);
  b->start = 0;
  for (; b->start < 31; b->start += 1)
    if (prob[b->start] != 0) break;
  b->len = 32 - b->start;
  for (i = 31; i >= 0; --i) {
    if (prob[i] != 0) break;
    b->len -= 1;
  }
  for (i = (int)b->start; i < (int)(b->start + b->len); ++i) b->p[i - b->start] = prob[i] / 65535.0f;
}

/* The SSE network code is not built (fuseSSE stays 0); this keeps the linker happy. */
struct _neuralnet;
int NeuralNetEvaluateSSE(const struct _neuralnet* pnn, float arInput[], float arOutput[]) {
  (void)pnn; (void)arInput; (void)arOutput;
  return -1;
}
