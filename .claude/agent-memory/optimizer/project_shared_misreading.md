---
name: shared-misreading
description: A Python reference written from the same C# reading can agree bit for bit with a wrong port; Unity's implicit behaviour (transform parenting, Destroy, `is Interface`) is where that happens
metadata:
  type: project
---

WP-40b's Python simulator and the C++ port agreed on all 54 sessions, and both were wrong: neither moved the children of a moved part, because the C# only sets
`transform.parent` and Unity does the rest. WP-41a found it while building with the mouse through the game host, not through the old gate.

**Why:** both sides were written from the visible C# lines. The same happened with `ModuleEngines : IResourceConsumer`: the method existed, the base class did not, and a
`dynamic_cast` fails silently.

**How to apply:** when a gate is green but the reference has the same author or source as the port, check separately what Unity does without code (parenting, `Destroy`,
activation, `is` on interfaces), and add one check from the outside (a saved file, a stock craft, a picture). See [[flight-fixture-lifecycle]].
