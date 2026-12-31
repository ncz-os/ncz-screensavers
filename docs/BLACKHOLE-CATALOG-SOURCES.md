# Black Hole catalog sources and enrichment

The object and source tables in `data/blackhole-objects.tsv` and
`data/blackhole-sources.tsv` supply the chooser presets and scene defaults.
`data/blackhole-enrichment.json` and `data/blackhole-references.tsv` supply
the cited data-panel fields. The enrichment can include a published value the
scene catalog does not use. `field_confidence` is a sparse map of confidence
labels for the supported fields. See `tools/bh_catalog_validate.py` for the
allowed labels. `illustrative_fields` identifies values the renderer models
or supplies as a scene default.

## Mass and spin

- `best_msun` is a central value in solar masses. Use `err_lo_msun` and
  `err_hi_msun` as positive magnitudes. Subtract the former and add the latter.
- `primary_best_msun` is the source-frame primary-component mass of a
  gravitational-wave event. The generator labels it as primary.
  For a remnant or another qualified value, `scope` qualifies the central
  value or range. The supported scopes are `remnant`, `southern-nucleus`,
  `jet-aligned-orbit`, and `compact-object`.
- `lower_limit_msun` and `upper_limit_msun` are bounds. A range uses
  `range_msun` or the paired `range_lo_msun` and `range_hi_msun` endpoints.
  Bounds and ranges can come from different models, as in HLX-1. The panel
  prefers a limit when both are present and uses the method to explain the
  alternate range. An omitted central value has no implied numeric value.
- Spin uses dimensionless `value` with optional error magnitudes, or
  `lower_limit` for a lower bound. The panel can display a contested method
  without a point estimate.

## Audit and references

`audit.catalog_checks` records the catalog value the reviewer examined at
the time of the check. `audit.corrections` records changes with the original
value, replacement, reason, and supporting reference keys.
`proposed_not_applied` records a proposal that has yet to be applied.
Use the data tables and structured enrichment fields for the current values.
Historical snapshots can differ after a correction lands. Audit status
summarizes the review, while a field's own confidence label carries its
specific uncertainty.

Verification dates record when a source was checked. Bibliography entries
whose verification notes begin with “Temporarily withdrawn” display as
withdrawn preprints. The validator rejects measured fields backed only
by such references.
