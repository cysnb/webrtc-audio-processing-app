top_incdir = include_directories('..')

executable('run-offline',
  'run-offline.cpp',
  install: false,
  include_directories: top_incdir,
  dependencies: [audio_processing_dep, absl_dep]
)

# C 语言示例：验证 C API 头文件可被纯 C 编译，并演示基本用法。
# 库本身是 C++ 实现，因此这里显式用 C++ 驱动链接。
executable('run-offline-c',
  'run-offline-c.c',
  install: false,
  include_directories: top_incdir,
  dependencies: [audio_processing_dep, absl_dep],
  link_language: 'cpp'
)
