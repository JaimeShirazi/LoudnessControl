# Implementation and resource efficiency

The user is working with a local JUCE development environment and is responsible for final compilation, runtime testing and integration.

Prioritise delivering useful implementation files promptly over exhaustive autonomous verification.

## Implementation

- Make the smallest complete functional change that satisfies the request.
- Preserve existing architecture, formatting, naming conventions and unrelated behaviour.
- Inspect relevant files and direct dependencies rather than exhaustively reviewing the repository.
- Prefer straightforward, maintainable implementations over speculative improvements and excessive defensive engineering.
- Do not expand the task to address unrelated issues. Report them separately if significant.
- Resolve ordinary implementation ambiguities using reasonable assumptions and disclose consequential decisions.

## Verification budget

Unless explicitly requested otherwise:

- Perform a focused static review of the modified code.
- Do not install dependencies, download SDKs or reconstruct a development environment.
- Do not compile the entire plugin.
- Do not create temporary build systems, mock JUCE implementations or test harnesses solely to verify a change.
- Do not generate or run exhaustive test suites.
- Do not perform repeated implementation and verification cycles.
- If verification requires significant additional work, leave it to the user and provide concise testing instructions instead.

Preserve real-time audio safety, thread safety, object lifetime correctness and cross-platform compatibility. These requirements still apply even when runtime verification is deferred.

## Deliverables and stopping conditions

- Write implementation changes to files as early as practical.
- For multi-stage tasks, publish recoverable implementation checkpoints before proceeding to subsequent stages.
- When working with uploaded archives, return only added and modified files, preserving their relative directory structure.
- Stop once the requested implementation is complete and has received a focused static review.
- Do not withhold files because compilation or runtime testing remains outstanding.
- If blocked, return the current implementation and explain the blocker rather than repeatedly attempting alternative solutions.
- Keep final explanations concise and include only meaningful changes, assumptions, known limitations and necessary manual testing.

An untested implementation that the user can inspect and compile is preferable to an excessively verified implementation that exhausts the available usage before delivery.

Explicit task-specific requests for deeper investigation or testing override these defaults.

## DSP investigations

- Reuse the local tools in `DSPTests` for DSP investigations and proportionate verification. `LoudnessControlCLI` runs the production DSP. On Windows, prefer `DSPTests/Test.ps1` to incrementally build, render and analyse a named batch.
- Use `analyse.py raw` and `analyse.py reference` to investigate sources and existing transformations before making DSP changes. The curated references illustrate beneficial processing. Read each category's `meta.txt` for its intent.
- Look for relationships that generalise across recordings and evaluate behaviour on held-out sources. Subjective listening remains the final measure of quality.
- Keep audio and numerical processing local. Start with compact summaries and request detailed diagnostics only for specific recordings or intervals. See `DSPTests/README.md` for commands.
