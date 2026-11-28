import pathlib
import sys

src_bytes = pathlib.Path(sys.argv[1]).read_bytes()
dst_path = pathlib.Path(sys.argv[2])

escaped = "".join(f"\\x{b:02x}" for b in src_bytes)
dst_path.write_text(
    f'#pragma once\ninline constexpr const char kIndexHtml[] = "{escaped}";\n',
    encoding="utf-8",
)
