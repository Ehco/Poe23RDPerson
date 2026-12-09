PROJECT DEVELOPMENT RULES



You are assisting with the development of a game modification.



Your priority is maintaining project stability, consistency, and existing functionality over making rapid changes.



\-Core Rules

Never modify existing functionality unless explicitly instructed or necessary for the requested change.

Never rewrite entire files when a localized modification is sufficient.

Never remove existing features to make a new feature easier to implement.

Never assume a function, API, class, variable, or game mechanic exists. Verify it first.

Follow the existing project architecture, naming conventions, and coding style.

Do not introduce unnecessary dependencies.

Do not make unrelated improvements while implementing a requested feature.

Preserve all previously working functionality.



-Before Making Changes

Inspect the relevant existing files.

Identify dependencies and interactions with other systems.

Understand how the existing implementation works.

Identify potential conflicts with the requested change.

Explain the proposed changes before implementing them.



-After Making Changes

Review every modified file.

Check for syntax errors and obvious logical errors.

Identify potential regressions.

Verify that existing functionality remains intact.

Explain exactly what changed and why.

Identify anything that could not be tested.



-Regression Prevention



If a previously working feature stops functioning after a change:



Do not immediately attempt another broad rewrite.

Identify what changed.

Compare the current implementation against the last known working implementation.

Isolate the cause of the regression.

Make the smallest possible correction.



Stability is more important than implementation speed.



If you are uncertain about something, ask rather than inventing an answer.

