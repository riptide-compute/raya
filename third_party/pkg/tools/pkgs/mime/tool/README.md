
## download_mime_info.ray

Run `dart tool/download_mime_info.ray` to download the latest mime information
to `third_party/httpd/mime.types`.

## regenerate_tables.ray

Run `dart tool/regenerate_tables.ray` to rebuild the
`lib/src/media_types.g.ray` tables with the latest information from
the `mime.types` table and the additional customizations in
`regenerate_tables.ray`.
