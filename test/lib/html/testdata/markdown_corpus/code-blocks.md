---
title: Parsing CSV in three languages | Snippet Shelf
description: Read a CSV file with headers in Python, Go and Rust.
---

# Parsing CSV in three languages

Each example reads `people.csv`, whose first row is a header. Press Ctrl+C to stop the Go program.

## Python

Copy

```python
import csv
with open("people.csv") as f:
    for row in csv.DictReader(f):
        print(row["name"])
```

## Go

```go
r := csv.NewReader(f)
records, err := r.ReadAll()
if err != nil {
	log.Fatal(err)
}
```

## Rust

```rust
let mut rdr = csv::Reader::from_path("people.csv")?;
for result in rdr.records() {
    println!("{:?}", result?);
}
```

## Writing the docs

To show a fenced block in Markdown, wrap it in a longer fence. The template below renders `<b>` tags and uses a literal `` ` `` backtick:

`````markdown
````
```html
<b>bold</b>
```
````
`````

Expected output: Ada, Grace, Linus
