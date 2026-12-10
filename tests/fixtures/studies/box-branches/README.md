# box-branches

A study of two branches for `gf-study run` (study spec 2.2): box-sized's
box (`box.step`) and set-up, meshed twice (`mesh` at 5, `coarse` at 8),
each mesh solved (`solve`, `solve-coarse`), and a derive step (`sizes`)
taking both solves' results through the study's own toolkit,
`toolkits/bytecount` (a shell script: the size in bytes of each file it
is handed). The two branches are independent, so they may run at the
same time; the tests prove they do with the fake ccx's rendezvous, where
each solve finishes only once the other has started.
