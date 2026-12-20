{
  "variables": {
    "ndi_dir": "<(module_root_dir)/ndi"
  },
  "targets": [{
    "target_name": "grandiose",
    "sources": [
      "src/addon.cc",
      "src/common.cc",
      "src/finder.cc",
      "src/receiver.cc",
      "src/routing.cc",
      "src/sender.cc"
    ],
    "include_dirs": [
      "<!(node -p \"require('node-addon-api').include_dir\")",
      "<(ndi_dir)/include"
    ],
    "defines": ["NAPI_VERSION=9", "NAPI_CPP_EXCEPTIONS", "NODE_ADDON_API_DISABLE_DEPRECATED"],
    "cflags_cc!": ["-fno-exceptions", "-std=gnu++17"],
    "cflags_cc": ["-std=c++20", "-fexceptions"],
    "xcode_settings": {
      "GCC_ENABLE_CPP_EXCEPTIONS": "YES",
      "CLANG_CXX_LANGUAGE_STANDARD": "c++20",
      "CLANG_CXX_LIBRARY": "libc++",
      "MACOSX_DEPLOYMENT_TARGET": "13.0"
    },
    "msvs_settings": {
      "VCCLCompilerTool": {
        "ExceptionHandling": 1,
        "AdditionalOptions": ["/std:c++20", "/utf-8"]
      }
    },
    "conditions": [
      ["OS == 'mac'", {
        "copies": [{
          "destination": "<(PRODUCT_DIR)",
          "files": [
            "<(ndi_dir)/lib/darwin-universal/libndi.dylib",
            "<(ndi_dir)/lib/darwin-universal/libndi_licenses.txt"
          ]
        }],
        "link_settings": {
          "libraries": ["-Wl,-rpath,@loader_path", "-lndi"],
          "library_dirs": ["<(ndi_dir)/lib/darwin-universal"]
        }
      }],
      ["OS == 'linux'", {
        "copies": [{
          "destination": "<(PRODUCT_DIR)",
          "files": [
            "<(ndi_dir)/lib/linux-<(target_arch)/libndi.so.6",
            "<(ndi_dir)/lib/linux-<(target_arch)/libndi_licenses.txt"
          ]
        }],
        "link_settings": {
          "libraries": ["-Wl,-rpath,'$$ORIGIN'", "-lndi"],
          "library_dirs": ["<(ndi_dir)/lib/linux-<(target_arch)"]
        }
      }],
      ["OS == 'win' and target_arch == 'x64'", {
        "copies": [{
          "destination": "<(PRODUCT_DIR)",
          "files": [
            "<(ndi_dir)/lib/win32-x64/Processing.NDI.Lib.x64.dll",
            "<(ndi_dir)/lib/win32-x64/Processing.NDI.Lib.Licenses.txt"
          ]
        }],
        "link_settings": {
          "libraries": ["Processing.NDI.Lib.x64.lib"],
          "library_dirs": ["<(ndi_dir)/lib/win32-x64"]
        }
      }],
      ["OS == 'win' and target_arch == 'ia32'", {
        "copies": [{
          "destination": "<(PRODUCT_DIR)",
          "files": [
            "<(ndi_dir)/lib/win32-ia32/Processing.NDI.Lib.x86.dll",
            "<(ndi_dir)/lib/win32-ia32/Processing.NDI.Lib.Licenses.txt"
          ]
        }],
        "link_settings": {
          "libraries": ["Processing.NDI.Lib.x86.lib"],
          "library_dirs": ["<(ndi_dir)/lib/win32-ia32"]
        }
      }]
    ]
  }]
}
