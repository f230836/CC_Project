# Setup (2 minutes)

1. Unzip into the root of your empty project folder so you get:
   ```
   CLAUDE.md
   .claude/agents/compiler-reviewer.md
   docs/PROJECT_BRIEF.md
   docs/REQUIREMENTS_INTERVIEW.md
   docs/PHASE_PLAN.md
   docs/QUALITY_GATES.md
   KICKOFF_PROMPT.md   (you can delete this after pasting)
   ```
2. Install a C toolchain on Windows if you don't have one: MSYS2 → `pacman -S mingw-w64-ucrt-x86_64-gcc make`, then check that `gcc --version` works in the VS Code terminal. If `make` fails with "Cannot create temporary file in C:\WINDOWS\", set `TMP` and `TEMP` to a writable folder first (PowerShell: `$env:TMP = "$env:LOCALAPPDATA\Temp"; $env:TEMP = $env:TMP`).
3. Open the folder in VS Code and open the Claude Code panel. Use your strongest model with high effort for Phases 1, 3, 4 and 6.
4. Paste the contents of KICKOFF_PROMPT.md and answer the interview questions.

## Prompts for the later phases (paste one per session, after approving the previous gate)
```
Phase N is approved. Implement Phase N+1 exactly as specified in docs/PHASE_PLAN.md, following CLAUDE.md and the inner loop in docs/QUALITY_GATES.md after every change. Keep docs/PROJECT_GUIDE.md current as you go. Finish by running the full Phase N+1 gate (including the compiler-reviewer subagent) and send me the gate report. Do not start Phase N+2.
```

Before the viva:
```
Run the Level 3 final-submission checks in docs/QUALITY_GATES.md. Then re-verify docs/PROJECT_GUIDE.md against the actual code, file by file, and fix every mismatch. Finally, generate 10 hard viva questions per phase owner, with answers grounded in our code.
```
