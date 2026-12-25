#!/bin/bash
for f in "$@"; do
  s=$(spirv-dis --raw-id "$f" 2>/dev/null | grep -v '^ *;' | grep -v 'OpSource\|OpLine\|OpString\|OpModuleProcessed' | sed -E 's/%[0-9]+/%/g; s/^ +//' | sort | md5sum | cut -c1-12)
  echo "$s $f"
done
