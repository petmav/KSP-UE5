---
name: wp51b-grammar-lessons
description: WP-51b Lingoona text forms - which generators restate Localizer rules, cite form for firstpass files, order churn in references
metadata:
  type: project
---

- Python references that format dictionary texts must import `core/tools/wp51b/lingoona_en.py`. When its rules change, regenerate wp37, wp38, wp38b, wp38c, wp38d, wp54, wp54b, wp54c, wp55 (wp38b and wp38c carry most texts).
- wp38 / wp38b generators order some dict keys from Python sets, so a rerun churns lines. Compare JSON values, not the text diff, and keep the old key order.
- C# cites into Assembly-CSharp-firstpass need the folder form (`// Lingoona/Grammar.cs:50`), and only above functions whose name exists in that file.
- Grammar::setAvailable(false) gives the managed fallback the wp03 IL rows were made with.
