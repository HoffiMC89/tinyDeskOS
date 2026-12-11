# Source this to get the ESP-IDF tools. It uses the copy in toolchain/ next to this folder when
# there is one; otherwise an ESP-IDF you installed yourself and pointed IDF_PATH at.
_here="${${(%):-%x}:A:h}"
if [ -d "$_here/../toolchain/esp-idf" ]; then
  export IDF_TOOLS_PATH="$_here/../toolchain/espressif"
  . "$_here/../toolchain/esp-idf/export.sh" > /dev/null
elif [ -n "$IDF_PATH" ] && [ -f "$IDF_PATH/export.sh" ]; then
  . "$IDF_PATH/export.sh" > /dev/null
else
  echo "tinyDeskOS: no ESP-IDF found. Install ESP-IDF 6.1 and set IDF_PATH, or put it in toolchain/esp-idf." >&2
fi
unset _here
