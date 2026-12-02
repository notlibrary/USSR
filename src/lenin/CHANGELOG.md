# Changelog

## Unreleased

- Discover OpenRouter text-chat models using `OPENROUTER_API_KEY`.
  `--openrouter --list-models` lists the eligible catalog. Experiments use
  the first eight models by default, with `--model-limit N` to adjust the count.

## 0.2.0
Refine pass 1 from REFINE.md; the new code is `more.su`.
- Search: `--beam K` shows the next model the top K answers that pass;
  `--mutate` gives each model a change to try, chosen by the criterion;
  `--crossover` has a model merge the two best after every cycle;
  `--diverse` makes an answer too like an earlier one lose ties;
  `--adaptive` orders the models by their wins in the history.
- Measuring: `--criteria` takes `lines`, `complexity`, `deps` and weights
  (`size:0.3,speed:0.7`); `--repeat N` times the speed N times (median and
  spread); `--mutants N` runs copies of the best, each without one line,
  through `--test`; `--sandbox` runs tests with HOME in DIR/sandbox.
- Answers: `--multi` keeps every fenced block as a file
  (`cycleN_model.ext.files/`, `{dir}` in a test); `--json` takes a JSON
  envelope of files, notes and assumptions; every reply is kept.
- `--lang python|ussr|js|sh|ruby|c` presets; a versioned prompt library
  (`--save-prompt NAME`, `--use-prompt NAME[@V]`); `--context N`.
- Cost: tokens per model (guessed at four bytes each), `--prices FILE`
  and `--money X`; `--retries N` with doubling waits.
- models.conf lines take `role=refine|draft|critic|judge`, `max_tokens=`
  and `timeout=`.
- Workflow: `--resume` reuses the answers in `--dir`, `--dry-run` prints
  the models, calls, cost and prompts, `--config FILE` (or `./lenin.conf`)
  holds the options, `--fake DIR` answers from canned replies.
- The report adds a Pareto front, copies (answers 90% like another or
  the baseline), whether a speed win is inside the noise, the mutants,
  `--explain` (why the winner won) and calls and tokens; it is also
  written as `report.html`, and `run.json` records the run. Another
  model's answer in a prompt is marked as data.
- `tests/lenin_more_test.su`: 94 checks; `tests/lenin_test.su` is
  unchanged but for the usage text.

## Unreleased
- From research/neuroslop_enrichment_and_refining.md: `--method funnel`, wide
  for the first cycle and a chain after it; the critic that lists what a draft
  leaves out is another model than its author when there is one, and a vote for
  one's own answer is not counted; the report says when the winner was picked
  among several passing answers with no hidden test; the record marks answers
  that passed the test and failed the hidden one as "fitted", and `--stats`
  gives the tests' leak.
- Runs in Moscow on `/bin/ussr`: HTTPS to the models through its OpenSSL, and
  with no shell each test runs as a program and its arguments (`--direct`, the
  default where there is no `/bin/sh`), its output to the log by
  `USSR_EXTERNAL_OUTPUT`.
- From research/refine_and_enrich.md: `--holdout`, a hidden test no model sees;
  `--patience`, `--target` and `--budget` to stop; the handoff carries the
  requirements so far and the known defects of other answers; and enrich refines
  again when it stalls on a failing best. The docs say enrichment is not voting.
- Refining as research/README.md defines it: `--task` and `--tasks FILE` add
  sub-tasks to the prompt, and `--refine N` refines in rounds, each drafting code
  from the prompt, testing it, and adding what the draft shows is missing, until
  a round finds nothing new. `tasks.md` lists them.
- Enrichment: `--score COMMAND`, a "what is better" suite whose last printed number
  ranks answers before size or speed, and `--method enrich`, the chain that stops
  once a cycle finds nothing better. The report has a score column.
- The record: every run adds to `~/.lenin/history.tsv`, and `--stats` reports pass
  rates and wins by model, and how often later cycles win or a baseline is beaten.

## 0.1.0
- First version: refines a prompt, gives it to several models for a number of
  cycles, measures each answer with a test (size, speed) and extracts the best;
  a blind vote of the models without a test; a baseline to compare with; a report.
