# Icons from ParaView

Copied unchanged from ParaView (https://gitlab.kitware.com/paraview/paraview),
commit `134c57f96c8bc6da32becbbb217001e3df7e8c61` (2026-11-17), so GridForge looks and works as ParaView does
(docs/survey/kitware-icons.md, section 6; David, 2026-11-17). The `pq`
names are kept so a later diff against ParaView is easy.

- From `Qt/Components/Resources/Icons/`: every `.svg` here except the three below
  (`pqWarp.svg`, Warp By Vector's, added 2026-11-17 from the same commit;
  `pqSlice.svg` and `pqGlyph.svg`, Slice's and Glyph's, added 2026-12-22 from
  the same commit, for a flow's slice and its arrows).
- From `Qt/Widgets/Resources/Icons/`: `pqDelete.svg`, `pqPlus.svg`, `pqMinus.svg`.

Licence: ParaView's BSD-3-Clause, `Copyright.txt` here as ParaView ships it
("Copyright (c) 2000 Kitware Inc."). ParaView's icons README
(`Qt/Components/Resources/Icons/README.md`) lists no icon under other terms
at this commit. Not taken: ParaView's own logo and application icon.
