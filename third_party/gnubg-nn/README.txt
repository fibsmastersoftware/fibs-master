gnubg-nn 0.17 evaluator (GNU Backgammon project, GPL v3 - see COPYING)
Source: https://git.savannah.gnu.org/cgit/gnubg/gnubg-nn.git (snapshot 2026-12-19), gnubg/ and gnubg/lib/
Networks: nngnubg.weights (GNU Backgammon 1.01) from
          https://alpha.gnu.org/gnu/gnubg/nn-training/1.01/nets/nngnubg.weights.bz2

Changes made for FIBS Master in December 2026, mostly for MSVC:
- config.h added (warning settings, NN_MAX_HIDDEN / NN_MAX_INPUT, inline).
- lib/neuralnet.c: variable-length arrays replaced by fixed-size arrays.
- eggmoveg.c: GCC case range "case 4 ... 15" expanded.
- eval.c: #undef max before the local max(); EvalBearoff1 call without the stray argument.
- osr.cc: variable-length array replaced by std::vector.
- *.h: CONST means const under MSVC too.
- bearoff1.c added: one-sided bear-off table computed at load (from makebear.cc),
  plus a stub for the unused SSE evaluator.
