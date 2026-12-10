# toolkit-versions: a toolkit whose program says its version

`versioned/` declares a required program, `fakeprog`, with the probe
that asks its version (`--version`, matched by `fakeprog ([0-9][0-9.]*)`)
and a repeatable derive stage. `fakeprog` here answers "fakeprog 3.1.4
(built for a test)", so the version read is 3.1.4. Kept apart from
`tests/fixtures/toolkits/`, whose folder the other cases read whole.
