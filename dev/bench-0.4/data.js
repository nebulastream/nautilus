window.BENCHMARK_DATA = {
  "lastUpdate": 1798280593278,
  "repoUrl": "https://github.com/nebulastream/nautilus",
  "entries": {
    "Tracing Benchmark": [
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "8896afb452dce581be94f249fb7954525e6ea966",
          "message": "Add the 0.4 NIR pipeline: tracer, conversion, backends, performance gate and features (#596)\n\nSquash of the whole 0.4 stack into one commit (absorbed PRs #570-#598, #580,\n#591 and #596): NIR data structures, verifier, text form, canonical form and\nhash, binary image and loader fuzzer; the NIR tracer and the optimizing\nconversion; the backend interface and nautilus-nir-run; the cut-over that makes\nthe NIR pipeline the engine default; tbc, cpp, asmjit (x86-64) and mlir\ncompiling NIR; the callgrind instruction-count gate in a pinned CI image and\nthe performance work that meets its targets; M4.6 modules and linking, M4.7\nthe promotion service, M4.8 debug info and profiling, M4.9 explain(),\naffected-tests and the memory-check skill; M3.8 to M3.10 optional passes with\nplugin pass hooks and cross-module inlining; and M2.2 to M2.8 cheaper paused\npasses, fewer copies, tracing diagnostics, explicit control flow and constant\ndata.\n\nThe history before this squash is kept in the archive branches\narchive/pre-squash/* and archive/pre-combine/m2-frontend-features.\n\nCo-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01B1U5x5viEedjqiQp6RM8ZX",
          "timestamp": "2026-12-05T15:16:58Z",
          "tree_id": "c25f0bf3b65bf46fe4f5aab233c3db3196d91c32",
          "url": "https://github.com/nebulastream/nautilus/commit/8896afb452dce581be94f249fb7954525e6ea966"
        },
        "date": 1796484537081,
        "tool": "catch2",
        "benches": [
          {
            "name": "ir_add",
            "value": 819.739,
            "range": "± 54.0674",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.4109,
            "range": "± 144.615",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.10347,
            "range": "± 163.958",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.40534,
            "range": "± 104.693",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.40481,
            "range": "± 343.686",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.72629,
            "range": "± 130.68",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.52006,
            "range": "± 171.255",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.1288,
            "range": "± 96.3149",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.54662,
            "range": "± 93.5656",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.47498,
            "range": "± 129.747",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.06191,
            "range": "± 285.927",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 30.9907,
            "range": "± 1.99706",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.27865,
            "range": "± 980.053",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 70.2017,
            "range": "± 2.244",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 6.93879,
            "range": "± 451.318",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 68.0977,
            "range": "± 26.1431",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 108.413,
            "range": "± 10.3433",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 16.7663,
            "range": "± 0.770617",
            "unit": "ns",
            "extra": "100 samples\n1349 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 85.9091,
            "range": "± 4.67543",
            "unit": "ns",
            "extra": "100 samples\n10865 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.29584,
            "range": "± 0.206118",
            "unit": "ns",
            "extra": "100 samples\n9993 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 25.5891,
            "range": "± 1.65872",
            "unit": "ns",
            "extra": "100 samples\n871 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.74461,
            "range": "± 204.355",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.60284,
            "range": "± 212.76",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 34.5187,
            "range": "± 28.433",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.39261,
            "range": "± 178.6",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.66195,
            "range": "± 121.903",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 54.4263,
            "range": "± 32.1546",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 673.847,
            "range": "± 52.7971",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 678.964,
            "range": "± 59.7621",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 20.5415,
            "range": "± 15.3096",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 10.0728,
            "range": "± 5.35774",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 62.9675,
            "range": "± 28.2266",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.34101,
            "range": "± 123.086",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.33909,
            "range": "± 105.507",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 17.6801,
            "range": "± 12.3754",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 16.4582,
            "range": "± 7.84799",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.54065,
            "range": "± 0.266788",
            "unit": "ns",
            "extra": "100 samples\n10798 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.9295,
            "range": "± 845.933",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.35966,
            "range": "± 38.4661",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 798.542,
            "range": "± 101.061",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 12.604,
            "range": "± 1.39721",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.27683,
            "range": "± 929.627",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.45582,
            "range": "± 0.169014",
            "unit": "ns",
            "extra": "100 samples\n9976 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 32.4716,
            "range": "± 5.05668",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 6.81814,
            "range": "± 85.8251",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 26.0197,
            "range": "± 3.13053",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 18.5572,
            "range": "± 1.03064",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 48.4586,
            "range": "± 3.10389",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.09006,
            "range": "± 0.175858",
            "unit": "ns",
            "extra": "100 samples\n10873 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.90092,
            "range": "± 223.798",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.9342,
            "range": "± 9.17555",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.63305,
            "range": "± 207.632",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.8769,
            "range": "± 764.21",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 7.28549,
            "range": "± 571.31",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 18.8961,
            "range": "± 1.2762",
            "unit": "ns",
            "extra": "100 samples\n1202 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 105.513,
            "range": "± 2.80425",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 25.6833,
            "range": "± 418.152",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 126.031,
            "range": "± 4.73022",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 166.799,
            "range": "± 4.53714",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 217.493,
            "range": "± 5.04211",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 16.8758,
            "range": "± 1.52054",
            "unit": "ns",
            "extra": "100 samples\n1383 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 47.0465,
            "range": "± 1.89688",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 10.7789,
            "range": "± 203.339",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 85.7565,
            "range": "± 3.09271",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 159.1,
            "range": "± 3.35424",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 102.506,
            "range": "± 3.46225",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.29106,
            "range": "± 874.426",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.43061,
            "range": "± 892.399",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.08442,
            "range": "± 110.673",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.80582,
            "range": "± 150.256",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.65692,
            "range": "± 196.315",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.48654,
            "range": "± 170.143",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.75243,
            "range": "± 915.334",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.08102,
            "range": "± 109.58",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.26898,
            "range": "± 158.55",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.00853,
            "range": "± 134.577",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.39838,
            "range": "± 135.877",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.7053,
            "range": "± 522.763",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.62539,
            "range": "± 140.436",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 39.8746,
            "range": "± 418.069",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.50814,
            "range": "± 135.331",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 39.1442,
            "range": "± 766.443",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.5954,
            "range": "± 431.679",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 12.9152,
            "range": "± 902.121",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.0941,
            "range": "± 394.52",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.9185,
            "range": "± 759.637",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 13.1442,
            "range": "± 512.93",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.3425,
            "range": "± 329.021",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.1891,
            "range": "± 275.95",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.2829,
            "range": "± 367.67",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.1211,
            "range": "± 486.73",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.1479,
            "range": "± 333.775",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.0765,
            "range": "± 371.347",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.4516,
            "range": "± 383.572",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 28.2074,
            "range": "± 670.965",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 15.0411,
            "range": "± 800.896",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 33.9682,
            "range": "± 737.952",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.4522,
            "range": "± 937.854",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 27.9818,
            "range": "± 433.963",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 115.08,
            "range": "± 1.75129",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.73513,
            "range": "± 113.692",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.77143,
            "range": "± 339.634",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.17802,
            "range": "± 616.869",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.73638,
            "range": "± 265.996",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.62213,
            "range": "± 534.686",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.9791,
            "range": "± 709.786",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.65667,
            "range": "± 326.032",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.84072,
            "range": "± 293.239",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.05885,
            "range": "± 265.746",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.19782,
            "range": "± 273.163",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 19.3388,
            "range": "± 1.42174",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 197.27,
            "range": "± 7.74946",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 24.6634,
            "range": "± 1.66346",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 276.672,
            "range": "± 5.68892",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.6365,
            "range": "± 1.37447",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 199.958,
            "range": "± 5.94163",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 882.894,
            "range": "± 8.56088",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.45694,
            "range": "± 1.75205",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 12.0532,
            "range": "± 2.52528",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 17.9916,
            "range": "± 3.16478",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 12.3657,
            "range": "± 2.04946",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 17.0085,
            "range": "± 3.66256",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 13.8922,
            "range": "± 2.70832",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 14.57,
            "range": "± 3.84146",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 12.1058,
            "range": "± 3.58532",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 13.7963,
            "range": "± 5.19864",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 13.3153,
            "range": "± 3.85349",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 31.8778,
            "range": "± 4.17828",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 277.659,
            "range": "± 11.5643",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 45.9009,
            "range": "± 7.60937",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 417.302,
            "range": "± 19.0841",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 33.1602,
            "range": "± 8.68691",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 256.9,
            "range": "± 14.0504",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 857.847,
            "range": "± 17.8856",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 705.27,
            "range": "± 54.5662",
            "unit": "ns",
            "extra": "100 samples\n32 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.88746,
            "range": "± 185.053",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.1939,
            "range": "± 390.093",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.83534,
            "range": "± 170.021",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.48672,
            "range": "± 365.335",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.07097,
            "range": "± 134.346",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.42733,
            "range": "± 238.357",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.25384,
            "range": "± 184.011",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.13654,
            "range": "± 175.587",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.79167,
            "range": "± 127.075",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.1898,
            "range": "± 1.29468",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 631.076,
            "range": "± 11.5188",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 21.5818,
            "range": "± 1.14564",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 844.757,
            "range": "± 14.2677",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 17.0103,
            "range": "± 1.13415",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 198.271,
            "range": "± 11.4409",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 814.168,
            "range": "± 52.5995",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "noreply@anthropic.com",
            "name": "Claude",
            "username": "claude"
          },
          "committer": {
            "email": "noreply@anthropic.com",
            "name": "Claude",
            "username": "claude"
          },
          "distinct": false,
          "id": "ae594b9032dfa35ad40b05dc98fbf860a60ee764",
          "message": "Merge main into nautilus-0.4\n\nBrings in the playground deployment and phone layout (#599, #601), the MLIR and\nLLVM pass selection with O-level presets (#600), the sign of -0.0 constants in\nthe cpp backend (#603) and the CI changes (#605).\n\nConflicts: benchmark.yml keeps 0.4's separate benchmark history and takes main's\nfork-safe commenting; docs/options.md and the option registry take the three new\noptions (dump.after_mlir_lowering, mlir.passPipeline, llvm.passPipeline);\nMLIRPassManager takes both new parameters (passPipeline, then verifyPasses) and\nthe NIR MLIR backend now honours mlir.passPipeline and writes the\nafter_mlir_lowering dump; the playground keeps 0.4's backend list (no bc) with\nmain's pass-config import.\n\nCo-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01B1U5x5viEedjqiQp6RM8ZX",
          "timestamp": "2026-12-05T15:31:12Z",
          "tree_id": "720b2fe9433ee96bb08c14017027ae30335b9145",
          "url": "https://github.com/nebulastream/nautilus/commit/ae594b9032dfa35ad40b05dc98fbf860a60ee764"
        },
        "date": 1796488035687,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 4.03855,
            "range": "± 142.166",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.69965,
            "range": "± 58.5438",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 41.289,
            "range": "± 2.49531",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.32216,
            "range": "± 722.29",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.60224,
            "range": "± 796.197",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.07183,
            "range": "± 159.153",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.64222,
            "range": "± 250.561",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 9.55731,
            "range": "± 642.88",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.69422,
            "range": "± 249.542",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 9.34921,
            "range": "± 662.094",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 1.89502,
            "range": "± 147.985",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 4.18838,
            "range": "± 352.775",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.97071,
            "range": "± 210.688",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.93934,
            "range": "± 381.711",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 18.3052,
            "range": "± 732.674",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 5.10919,
            "range": "± 98.7302",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 45.7951,
            "range": "± 824.344",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 5.1638,
            "range": "± 708.241",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 45.0438,
            "range": "± 676.518",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 21.4564,
            "range": "± 1.3798",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 809.379,
            "range": "± 109.952",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.07788,
            "range": "± 220.698",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.6352,
            "range": "± 731.081",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.11066,
            "range": "± 238.386",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.7982,
            "range": "± 555.059",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.14042,
            "range": "± 254.609",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.67508,
            "range": "± 306.673",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.31655,
            "range": "± 377.156",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.4424,
            "range": "± 324.689",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.90687,
            "range": "± 234.007",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.6618,
            "range": "± 2.45326",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 826.706,
            "range": "± 14.8606",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 24.9523,
            "range": "± 5.13347",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1085.42,
            "range": "± 14291.7",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 17.7404,
            "range": "± 2.56699",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 201.105,
            "range": "± 15.3468",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 811.014,
            "range": "± 123.366",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 931.368,
            "range": "± 81.5632",
            "unit": "ns",
            "extra": "100 samples\n27 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.02833,
            "range": "± 1.11623",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.24699,
            "range": "± 207.087",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.59983,
            "range": "± 154.821",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.54174,
            "range": "± 280.538",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.03848,
            "range": "± 204.954",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.71856,
            "range": "± 173.493",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.29993,
            "range": "± 101.516",
            "unit": "us",
            "extra": "100 samples\n20 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.72539,
            "range": "± 174.885",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.64254,
            "range": "± 142.76",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.25418,
            "range": "± 380.759",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 39.8962,
            "range": "± 4.44024",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.48801,
            "range": "± 1.02203",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 82.6462,
            "range": "± 5.7608",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.1714,
            "range": "± 768.113",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 73.0814,
            "range": "± 5.35939",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 115.693,
            "range": "± 36.9943",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 59.9414,
            "range": "± 23.8895",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 560.765,
            "range": "± 86.716",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 573.021,
            "range": "± 91.2428",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 22.1955,
            "range": "± 9.89562",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 14.2378,
            "range": "± 6.97887",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 89.5174,
            "range": "± 32.439",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.28043,
            "range": "± 139.256",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.24948,
            "range": "± 125.392",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 21.5945,
            "range": "± 692.57",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 34.9034,
            "range": "± 20.5119",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 1.90806,
            "range": "± 111.474",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.55306,
            "range": "± 161.627",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 3.03186,
            "range": "± 0.313612",
            "unit": "ns",
            "extra": "100 samples\n9719 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.22555,
            "range": "± 411.086",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.81089,
            "range": "± 585.647",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 904.767,
            "range": "± 98.5192",
            "unit": "ns",
            "extra": "100 samples\n37 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 25.2524,
            "range": "± 2.06878",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.1282,
            "range": "± 1.00069",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.03999,
            "range": "± 0.573823",
            "unit": "ns",
            "extra": "100 samples\n6561 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 40.7879,
            "range": "± 5.66121",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 9.32072,
            "range": "± 50.5927",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 45.568,
            "range": "± 5.41419",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 27.9935,
            "range": "± 4.38706",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 73.189,
            "range": "± 6.54409",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.49412,
            "range": "± 0.22691",
            "unit": "ns",
            "extra": "100 samples\n9880 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.23447,
            "range": "± 351.304",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.5669,
            "range": "± 117.508",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 5.57261,
            "range": "± 631.278",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 22.1249,
            "range": "± 1.71567",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 9.77721,
            "range": "± 1.09955",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 24.3647,
            "range": "± 3.90492",
            "unit": "ns",
            "extra": "100 samples\n1046 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 118.989,
            "range": "± 5.83847",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 28.6323,
            "range": "± 246.355",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 165.76,
            "range": "± 8.17507",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 219.799,
            "range": "± 10.7393",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 259.049,
            "range": "± 8.57314",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 22.3552,
            "range": "± 2.30988",
            "unit": "ns",
            "extra": "100 samples\n1087 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 29.4365,
            "range": "± 2.97001",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 9.30355,
            "range": "± 51.8562",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 102.711,
            "range": "± 3.5265",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 178.341,
            "range": "± 6.58905",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 110.356,
            "range": "± 7.49813",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 20.5239,
            "range": "± 1.74873",
            "unit": "ns",
            "extra": "100 samples\n1197 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 103.852,
            "range": "± 10.8465",
            "unit": "ns",
            "extra": "100 samples\n8808 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.48408,
            "range": "± 0.275685",
            "unit": "ns",
            "extra": "100 samples\n7668 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.813,
            "range": "± 1.7963",
            "unit": "ns",
            "extra": "100 samples\n849 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "fd27a06ab7b8ca6e3aee11c22442c2aad4575009",
          "message": "[PR 12] M4 exit (M4.10) (#604)\n\nThe M4 exit: the gates measured against the recorded 0.3 baselines, decision D3, and the explicit list of what needs the reference machine, the nebulastream-0.4 job or the tpch-duck job.\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01B1U5x5viEedjqiQp6RM8ZX",
          "timestamp": "2026-12-05T16:45:34Z",
          "tree_id": "b58b54fd6bf7c49569b0d4680e0f36b944f26ddc",
          "url": "https://github.com/nebulastream/nautilus/commit/fd27a06ab7b8ca6e3aee11c22442c2aad4575009"
        },
        "date": 1796489467845,
        "tool": "catch2",
        "benches": [
          {
            "name": "comp_mlir_add",
            "value": 2.46916,
            "range": "± 134.722",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.63648,
            "range": "± 130.392",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.35389,
            "range": "± 103.337",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.3852,
            "range": "± 184.672",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 9.16191,
            "range": "± 210.945",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.508,
            "range": "± 228.557",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 9.52049,
            "range": "± 207.504",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.64946,
            "range": "± 190.906",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 4.10455,
            "range": "± 182.079",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 4.15263,
            "range": "± 238.37",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.89468,
            "range": "± 190.576",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 21.2092,
            "range": "± 357.285",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.9165,
            "range": "± 204.169",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 55.3071,
            "range": "± 372.426",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.71816,
            "range": "± 156.462",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 54.3496,
            "range": "± 368.874",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 24.4002,
            "range": "± 235.295",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1233.76,
            "range": "± 158858",
            "unit": "ns",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.04477,
            "range": "± 225.822",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.96824,
            "range": "± 408.107",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.10393,
            "range": "± 239.61",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.35438,
            "range": "± 347.04",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.49155,
            "range": "± 420.176",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.14806,
            "range": "± 295.45",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.74536,
            "range": "± 188.92",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.21349,
            "range": "± 275.064",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.1572,
            "range": "± 207.181",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.70236,
            "range": "± 644.557",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 46.8714,
            "range": "± 3.75623",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 11.0385,
            "range": "± 1.42784",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 105.345,
            "range": "± 12.1729",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.68577,
            "range": "± 808.601",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 95.8041,
            "range": "± 7.84711",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 155.883,
            "range": "± 11.0596",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 65.9997,
            "range": "± 15.6092",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 699.267,
            "range": "± 62.8288",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 700.276,
            "range": "± 71.2711",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 19.5286,
            "range": "± 418.394",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 15.7948,
            "range": "± 4.70447",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 103.6,
            "range": "± 102.517",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.4997,
            "range": "± 89.5821",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.49684,
            "range": "± 88.015",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 20.2576,
            "range": "± 558.823",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 38.7681,
            "range": "± 13.6724",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1086.93,
            "range": "± 123723",
            "unit": "ns",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.59856,
            "range": "± 333.192",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 7.08423,
            "range": "± 1.0314",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.63462,
            "range": "± 345.831",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.69136,
            "range": "± 773.94",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.73593,
            "range": "± 357.658",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.21416,
            "range": "± 538.925",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.1596,
            "range": "± 561.242",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.97152,
            "range": "± 367.528",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.36546,
            "range": "± 276.045",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 24.3701,
            "range": "± 2.62448",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 983.107,
            "range": "± 12.1699",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 30.566,
            "range": "± 5.18938",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1288.16,
            "range": "± 31883.3",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 24.3607,
            "range": "± 4.65245",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 256.952,
            "range": "± 19.1265",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1041.0600000000002,
            "range": "± 99143",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.40834,
            "range": "± 292.577",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.88505,
            "range": "± 124.489",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 3.93617,
            "range": "± 0.375821",
            "unit": "ns",
            "extra": "100 samples\n6337 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 8.79827,
            "range": "± 952.43",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.61907,
            "range": "± 65.6943",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 1022.03,
            "range": "± 77034.59999999999",
            "unit": "ns",
            "extra": "100 samples\n26 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 21.0053,
            "range": "± 1.7552",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 8.8857,
            "range": "± 1.25236",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 5.68573,
            "range": "± 0.917827",
            "unit": "ns",
            "extra": "100 samples\n4034 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 79.4572,
            "range": "± 5.65",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 18.0825,
            "range": "± 518.985",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 97.6114,
            "range": "± 18.003",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 60.5069,
            "range": "± 9.06681",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 146.323,
            "range": "± 15.6862",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.0886,
            "range": "± 0.365626",
            "unit": "ns",
            "extra": "100 samples\n6336 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 6.67769,
            "range": "± 706.518",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.76149,
            "range": "± 51.8438",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 3.84346,
            "range": "± 547.035",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 17.6318,
            "range": "± 1.24524",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 12.787,
            "range": "± 1.80622",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 29.4927,
            "range": "± 2.26308",
            "unit": "ns",
            "extra": "100 samples\n656 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 159.05,
            "range": "± 21.4169",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 40.9673,
            "range": "± 708.151",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 194.991,
            "range": "± 9.72078",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 311.823,
            "range": "± 51.2119",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 338.675,
            "range": "± 11.1115",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 25.0404,
            "range": "± 1.95673",
            "unit": "ns",
            "extra": "100 samples\n757 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 57.1988,
            "range": "± 4.06151",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 12.3492,
            "range": "± 54.1531",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 108.919,
            "range": "± 9.69334",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 201.845,
            "range": "± 7.36199",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 132.782,
            "range": "± 5.24691",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.03363,
            "range": "± 222.707",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 5.02668,
            "range": "± 212.551",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 46.3338,
            "range": "± 5.656",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 25.8635,
            "range": "± 2.52222",
            "unit": "ns",
            "extra": "100 samples\n692 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 167.15,
            "range": "± 7.53718",
            "unit": "ns",
            "extra": "100 samples\n6293 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 4.53174,
            "range": "± 0.651831",
            "unit": "ns",
            "extra": "100 samples\n4740 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 32.5004,
            "range": "± 3.05539",
            "unit": "ns",
            "extra": "100 samples\n571 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "noreply@anthropic.com",
            "name": "Claude",
            "username": "claude"
          },
          "committer": {
            "email": "noreply@anthropic.com",
            "name": "Claude",
            "username": "claude"
          },
          "distinct": false,
          "id": "c59c9c36a244e9d352733b70c171c5dd0e9beb6e",
          "message": "Merge nautilus-0.4 into claude/sync-main-into-0.4-2\n\nBrings in #604 (M4 exit) so the main sync lands as a fast-forward of the current base.\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01B1U5x5viEedjqiQp6RM8ZX",
          "timestamp": "2026-12-05T16:45:57Z",
          "tree_id": "6b7db1739c923b134458405884589dd3a58c18ae",
          "url": "https://github.com/nebulastream/nautilus/commit/c59c9c36a244e9d352733b70c171c5dd0e9beb6e"
        },
        "date": 1796490738919,
        "tool": "catch2",
        "benches": [
          {
            "name": "ir_add",
            "value": 818.448,
            "range": "± 90.5349",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.39165,
            "range": "± 164.155",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.1506,
            "range": "± 205.893",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.41697,
            "range": "± 209.025",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.32746,
            "range": "± 241.556",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.76627,
            "range": "± 299.185",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.49206,
            "range": "± 186.986",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.12423,
            "range": "± 59.9129",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.52922,
            "range": "± 115.246",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.51264,
            "range": "± 161.207",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.20817,
            "range": "± 450.484",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 31.8906,
            "range": "± 3.77275",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.40811,
            "range": "± 618.85",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 72.0773,
            "range": "± 4.46593",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.33198,
            "range": "± 899.851",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 65.5515,
            "range": "± 4.40773",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 107.581,
            "range": "± 10.4854",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 54.4121,
            "range": "± 18.9895",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 674.938,
            "range": "± 61.9816",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 676.277,
            "range": "± 67.3241",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.22472,
            "range": "± 124.255",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.35898,
            "range": "± 141.038",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.0984,
            "range": "± 122.202",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.82611,
            "range": "± 161.671",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.742,
            "range": "± 213.741",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.4804,
            "range": "± 172.338",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.68891,
            "range": "± 198.772",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.07644,
            "range": "± 119.971",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.26364,
            "range": "± 171.541",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.08852,
            "range": "± 246.744",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.39823,
            "range": "± 142.809",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.842,
            "range": "± 197.181",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.62921,
            "range": "± 155.17",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 40.515,
            "range": "± 362.816",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.53388,
            "range": "± 144.698",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 39.7047,
            "range": "± 328.2",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.7394,
            "range": "± 176.874",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 12.8221,
            "range": "± 367.999",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.156,
            "range": "± 395.29",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.6131,
            "range": "± 339.524",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 13.1244,
            "range": "± 374.993",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.3164,
            "range": "± 353.322",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.2282,
            "range": "± 418.699",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.2713,
            "range": "± 335.911",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.131,
            "range": "± 353.48",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.1164,
            "range": "± 368.041",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.0921,
            "range": "± 328.07",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.4287,
            "range": "± 396.424",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 28.2572,
            "range": "± 495.221",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 14.9651,
            "range": "± 385.968",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 34.8304,
            "range": "± 693.198",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.3555,
            "range": "± 356.082",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 28.4837,
            "range": "± 491.578",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 119.413,
            "range": "± 1.09378",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.7538,
            "range": "± 146.413",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.79111,
            "range": "± 285.181",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.14322,
            "range": "± 613.507",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.66521,
            "range": "± 252.031",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.59909,
            "range": "± 541.6",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.85982,
            "range": "± 280.72",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.66605,
            "range": "± 381.405",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.75142,
            "range": "± 279.899",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.99945,
            "range": "± 313.194",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.15678,
            "range": "± 292.638",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 19.3034,
            "range": "± 1.55745",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 195.15,
            "range": "± 5.56373",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 24.8135,
            "range": "± 2.36392",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 278.859,
            "range": "± 6.9438",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.65,
            "range": "± 1.49613",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 196.114,
            "range": "± 7.63796",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 903.705,
            "range": "± 12.7387",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.71392,
            "range": "± 2.58472",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 12.1027,
            "range": "± 3.34857",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 18.0497,
            "range": "± 3.50159",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 12.2874,
            "range": "± 3.51398",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 17.2905,
            "range": "± 4.61535",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 13.8147,
            "range": "± 3.17327",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 14.477,
            "range": "± 4.1689",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 12.0781,
            "range": "± 3.12292",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 13.2242,
            "range": "± 3.62324",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 13.2956,
            "range": "± 3.70786",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 33.6794,
            "range": "± 7.92972",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 274.604,
            "range": "± 12.8398",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 45.648,
            "range": "± 6.81645",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 413.89,
            "range": "± 12.4698",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 32.9481,
            "range": "± 6.37496",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 260.939,
            "range": "± 41.2442",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 859.908,
            "range": "± 18.5982",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 16.9099,
            "range": "± 1.07531",
            "unit": "ns",
            "extra": "100 samples\n1350 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 86.5935,
            "range": "± 5.13406",
            "unit": "ns",
            "extra": "100 samples\n10965 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.2947,
            "range": "± 0.213332",
            "unit": "ns",
            "extra": "100 samples\n10056 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 26.0794,
            "range": "± 1.9315",
            "unit": "ns",
            "extra": "100 samples\n889 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.48439,
            "range": "± 0.28034",
            "unit": "ns",
            "extra": "100 samples\n10966 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.88113,
            "range": "± 602.062",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.35493,
            "range": "± 36.1642",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 833.433,
            "range": "± 179.294",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 12.9874,
            "range": "± 2.835",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.42471,
            "range": "± 967.014",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.36957,
            "range": "± 0.24763",
            "unit": "ns",
            "extra": "100 samples\n10493 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 31.352,
            "range": "± 4.65483",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 6.76439,
            "range": "± 74.0294",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 24.6856,
            "range": "± 3.50222",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 16.7401,
            "range": "± 1.53637",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 48.8383,
            "range": "± 3.46428",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 1.99212,
            "range": "± 0.190996",
            "unit": "ns",
            "extra": "100 samples\n11628 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.9287,
            "range": "± 217.43",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.95137,
            "range": "± 17.66",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.63446,
            "range": "± 161.405",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 11.092,
            "range": "± 823.642",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 7.40724,
            "range": "± 774.091",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 18.9636,
            "range": "± 0.956405",
            "unit": "ns",
            "extra": "100 samples\n1211 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 106.349,
            "range": "± 3.02578",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 26.1038,
            "range": "± 102.353",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 123.73,
            "range": "± 4.43122",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 169.077,
            "range": "± 4.63709",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 219.681,
            "range": "± 5.63246",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 16.4758,
            "range": "± 1.2289",
            "unit": "ns",
            "extra": "100 samples\n1389 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 47.7292,
            "range": "± 2.43082",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 10.8284,
            "range": "± 128.138",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 84.8088,
            "range": "± 3.04207",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 160.925,
            "range": "± 4.13404",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 101.814,
            "range": "± 5.00269",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.65452,
            "range": "± 220.24",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.62987,
            "range": "± 236.397",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 33.0858,
            "range": "± 13.4479",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 715.717,
            "range": "± 60.9551",
            "unit": "ns",
            "extra": "100 samples\n32 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.91353,
            "range": "± 275.871",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.35443,
            "range": "± 581.933",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.90998,
            "range": "± 191.953",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.42226,
            "range": "± 381.401",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.99145,
            "range": "± 219.925",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.49028,
            "range": "± 244.283",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.04435,
            "range": "± 230.605",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.22116,
            "range": "± 394.159",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.86281,
            "range": "± 149.19",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 17.4197,
            "range": "± 2.61097",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 640.791,
            "range": "± 15.6444",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 21.9654,
            "range": "± 1.50335",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 874.516,
            "range": "± 13.2048",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.37,
            "range": "± 3.24886",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 197.667,
            "range": "± 7.23026",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 799.423,
            "range": "± 79.153",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.35629,
            "range": "± 158.49",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.63857,
            "range": "± 114.49",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "25e68354b041021212d6c918921ff9e84beeb3a1",
          "message": "[PR 13] Portable reuse (M5.1–M5.5) (#607)\n\nPortable reuse: process-local and portable pointers, runtime bindings, provenance and eligibility (explain() persistability), self-contained export of exporter modules, and save, inspect and load of NIR images.\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01B1U5x5viEedjqiQp6RM8ZX",
          "timestamp": "2026-12-05T17:29:54Z",
          "tree_id": "694fe46f31ede7062847b5ae3e2731d177a68e92",
          "url": "https://github.com/nebulastream/nautilus/commit/25e68354b041021212d6c918921ff9e84beeb3a1"
        },
        "date": 1796492466819,
        "tool": "catch2",
        "benches": [
          {
            "name": "tiered_twotier_addOne",
            "value": 27.9335,
            "range": "± 14.9853",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 662.336,
            "range": "± 42.8643",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 662.511,
            "range": "± 24.5943",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.34568,
            "range": "± 123.527",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.64829,
            "range": "± 37.208",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.57707,
            "range": "± 0.345576",
            "unit": "ns",
            "extra": "100 samples\n11061 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.90792,
            "range": "± 854.481",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.36745,
            "range": "± 37.5333",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 790.578,
            "range": "± 80.8399",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 12.3725,
            "range": "± 1.44759",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.1869,
            "range": "± 593.677",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.27968,
            "range": "± 0.162262",
            "unit": "ns",
            "extra": "100 samples\n10353 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 32.5419,
            "range": "± 4.63657",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 6.88843,
            "range": "± 462.188",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 25.4926,
            "range": "± 2.22458",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 17.8956,
            "range": "± 3.67083",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 47.7824,
            "range": "± 1.2543",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.07178,
            "range": "± 0.16043",
            "unit": "ns",
            "extra": "100 samples\n10846 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.92178,
            "range": "± 254.448",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.94214,
            "range": "± 10.4701",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.62943,
            "range": "± 184.276",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.9275,
            "range": "± 781.917",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 7.24357,
            "range": "± 372.904",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 19.125,
            "range": "± 1.5248",
            "unit": "ns",
            "extra": "100 samples\n1180 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 106.069,
            "range": "± 3.2003",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 25.7143,
            "range": "± 317.312",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 123.405,
            "range": "± 4.12587",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 165.681,
            "range": "± 4.306",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 216.874,
            "range": "± 4.78689",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 16.1499,
            "range": "± 0.711927",
            "unit": "ns",
            "extra": "100 samples\n1396 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 47.2079,
            "range": "± 1.51291",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 10.7704,
            "range": "± 102.972",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 85.7265,
            "range": "± 8.01833",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 160.395,
            "range": "± 3.73671",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 103.113,
            "range": "± 3.09581",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 16.6519,
            "range": "± 1.01002",
            "unit": "ns",
            "extra": "100 samples\n1333 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 77.0627,
            "range": "± 1.91598",
            "unit": "ns",
            "extra": "100 samples\n12269 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.21493,
            "range": "± 0.133811",
            "unit": "ns",
            "extra": "100 samples\n10796 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 25.4259,
            "range": "± 1.45393",
            "unit": "ns",
            "extra": "100 samples\n873 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.22518,
            "range": "± 62.6427",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.36401,
            "range": "± 26.5983",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.19056,
            "range": "± 851.186",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.91702,
            "range": "± 875.904",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.77583,
            "range": "± 852.888",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.53471,
            "range": "± 619.158",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.71894,
            "range": "± 766.704",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.14857,
            "range": "± 748.998",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.3363,
            "range": "± 881.496",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.08948,
            "range": "± 851.107",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.38712,
            "range": "± 17.2088",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.7523,
            "range": "± 57.6505",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.61128,
            "range": "± 22.279",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 40.0979,
            "range": "± 938.056",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.4928,
            "range": "± 20.5369",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 39.1934,
            "range": "± 255.949",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.6478,
            "range": "± 718.852",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 12.8078,
            "range": "± 257.018",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.059,
            "range": "± 138.472",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.4502,
            "range": "± 96.6961",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 12.9994,
            "range": "± 101.383",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.3354,
            "range": "± 879.97",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.1932,
            "range": "± 277.61",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.172,
            "range": "± 106.899",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.1111,
            "range": "± 737.631",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.0523,
            "range": "± 129.667",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.038,
            "range": "± 380.894",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.4393,
            "range": "± 716.456",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 27.921,
            "range": "± 593.669",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 14.8704,
            "range": "± 121.375",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 33.9699,
            "range": "± 391.704",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.3219,
            "range": "± 143.89",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 28.0695,
            "range": "± 890.835",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 115.376,
            "range": "± 1.82517",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.73927,
            "range": "± 129.786",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.69248,
            "range": "± 242.125",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.13986,
            "range": "± 658.475",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.56905,
            "range": "± 240.846",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.68399,
            "range": "± 390.763",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.82061,
            "range": "± 307.905",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.69893,
            "range": "± 313.963",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.02169,
            "range": "± 414.478",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.96546,
            "range": "± 284.559",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.14751,
            "range": "± 287.487",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 20.2027,
            "range": "± 1.94277",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 210.171,
            "range": "± 7.19382",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 25.3463,
            "range": "± 1.54849",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 293.487,
            "range": "± 10.1541",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 20.0793,
            "range": "± 1.55444",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 211.545,
            "range": "± 7.99243",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1028.32,
            "range": "± 62236.4",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.49566,
            "range": "± 2.08315",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 12.3267,
            "range": "± 2.61335",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 17.8726,
            "range": "± 3.22623",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 12.6823,
            "range": "± 3.14233",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 17.2376,
            "range": "± 3.08291",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 14.0442,
            "range": "± 2.60182",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 14.268,
            "range": "± 2.04936",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 12.0641,
            "range": "± 1.91545",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 13.395,
            "range": "± 2.74868",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 13.6539,
            "range": "± 2.98926",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 32.5843,
            "range": "± 5.65149",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 273.962,
            "range": "± 9.63476",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 46.0015,
            "range": "± 6.96994",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 492.827,
            "range": "± 808.116",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 32.6475,
            "range": "± 5.07346",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 254.716,
            "range": "± 11.5414",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 941.977,
            "range": "± 872.601",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.70221,
            "range": "± 205.148",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.49158,
            "range": "± 201.924",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 31.5623,
            "range": "± 2.02007",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 809.505,
            "range": "± 67.9561",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.44516,
            "range": "± 106.832",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.10973,
            "range": "± 191.071",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.40515,
            "range": "± 86.5279",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.41907,
            "range": "± 179.937",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.82015,
            "range": "± 131.271",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.50026,
            "range": "± 96.8058",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.11683,
            "range": "± 80.2462",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.53388,
            "range": "± 112.456",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.63008,
            "range": "± 142.004",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.05184,
            "range": "± 308.743",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 33.0234,
            "range": "± 2.38092",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.72387,
            "range": "± 821.645",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 76.9173,
            "range": "± 4.1673",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.4413,
            "range": "± 435.099",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 71.2592,
            "range": "± 4.239",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 108.403,
            "range": "± 6.36292",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 687.32,
            "range": "± 48.6794",
            "unit": "ns",
            "extra": "100 samples\n33 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.91342,
            "range": "± 168.098",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.25578,
            "range": "± 496.27",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.86352,
            "range": "± 140.306",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.44413,
            "range": "± 307.982",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.05425,
            "range": "± 157.59",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.37077,
            "range": "± 182.37",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.04241,
            "range": "± 225.73",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.07026,
            "range": "± 174.812",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.74261,
            "range": "± 165.294",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.1368,
            "range": "± 878.723",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 615.466,
            "range": "± 10.9808",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 22.0426,
            "range": "± 1.87228",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 858.766,
            "range": "± 16.9334",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 17.4491,
            "range": "± 2.85996",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 198.756,
            "range": "± 21.5103",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 814.615,
            "range": "± 62.7662",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "054322930f11419e9cbad0c506ad23d1d3912143",
          "message": "[PR 14] Semantics: folding, declared effects, cheaper exceptions, plugin API (M6.1–M6.4) (#608)\n\nM6.1 D10/D11 division folding and masked shifts; M6.2 declared effects (no_throw, pure, readonly, write_only, arg_mem_only) with engine.checkDeclarations; M6.3 cheaper exceptions and exception statistics; M6.4 plugin API on widths and op flags (isUnsignedOp).\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01B1U5x5viEedjqiQp6RM8ZX",
          "timestamp": "2026-12-05T18:02:47Z",
          "tree_id": "133eeddf4c98f6239e369b2040a13485961b698a",
          "url": "https://github.com/nebulastream/nautilus/commit/054322930f11419e9cbad0c506ad23d1d3912143"
        },
        "date": 1796494865354,
        "tool": "catch2",
        "benches": [
          {
            "name": "ir_add",
            "value": 1290.8500000000001,
            "range": "± 84059.2",
            "unit": "ns",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.14136,
            "range": "± 204.04",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.00692,
            "range": "± 309.199",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.12309,
            "range": "± 161.618",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.46977,
            "range": "± 434.719",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.67297,
            "range": "± 216.948",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.31234,
            "range": "± 184.636",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.71559,
            "range": "± 137.339",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.29772,
            "range": "± 184.857",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.19922,
            "range": "± 165.976",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.60528,
            "range": "± 535.799",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 48.3854,
            "range": "± 3.57608",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.7645,
            "range": "± 962.485",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 108.509,
            "range": "± 5.86976",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.35491,
            "range": "± 839.921",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 100.734,
            "range": "± 8.53452",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 156.32,
            "range": "± 12.6615",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.35123,
            "range": "± 120.605",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.55148,
            "range": "± 118.101",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.24105,
            "range": "± 105.44",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.17321,
            "range": "± 194.073",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 9.20607,
            "range": "± 193.972",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.1756,
            "range": "± 151.218",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 9.12112,
            "range": "± 252.294",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.19364,
            "range": "± 102.834",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.80774,
            "range": "± 171.977",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.464,
            "range": "± 138.681",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.08329,
            "range": "± 128.795",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 22.6059,
            "range": "± 1.46868",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.11222,
            "range": "± 145.608",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 17.147,
            "range": "± 260.323",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.03946,
            "range": "± 193.662",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 15.9068,
            "range": "± 337.502",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 27.0054,
            "range": "± 231.244",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 79.1823,
            "range": "± 25.2669",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 684.06,
            "range": "± 59.3815",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 684.609,
            "range": "± 58.8227",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 21.1097,
            "range": "± 344.402",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 23.6179,
            "range": "± 6.30225",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 128.123,
            "range": "± 21.9858",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.48138,
            "range": "± 87.6293",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.48497,
            "range": "± 80.9578",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 22.7366,
            "range": "± 620.979",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 61.0112,
            "range": "± 16.1093",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 24.1332,
            "range": "± 2.08498",
            "unit": "ns",
            "extra": "100 samples\n1226 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 119.373,
            "range": "± 5.80484",
            "unit": "ns",
            "extra": "100 samples\n8364 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 4.30761,
            "range": "± 0.872051",
            "unit": "ns",
            "extra": "100 samples\n7740 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 37.6861,
            "range": "± 4.3272",
            "unit": "ns",
            "extra": "100 samples\n733 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.11267,
            "range": "± 273.707",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.88859,
            "range": "± 237.121",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 59.9665,
            "range": "± 4.29504",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.18855,
            "range": "± 0.558467",
            "unit": "ns",
            "extra": "100 samples\n8458 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.69158,
            "range": "± 627.153",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.92376,
            "range": "± 44.4351",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 956.657,
            "range": "± 88.2052",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 28.633,
            "range": "± 2.57975",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.87268,
            "range": "± 714.819",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 5.18192,
            "range": "± 0.317194",
            "unit": "ns",
            "extra": "100 samples\n5736 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 46.8429,
            "range": "± 6.54207",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 11.2624,
            "range": "± 90.3297",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 50.4415,
            "range": "± 5.38935",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 34.3218,
            "range": "± 3.84892",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 93.5515,
            "range": "± 23.0829",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.49519,
            "range": "± 0.30289",
            "unit": "ns",
            "extra": "100 samples\n8445 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.89928,
            "range": "± 483.828",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.67814,
            "range": "± 42.2668",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 6.51524,
            "range": "± 1.10139",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 25.4598,
            "range": "± 2.21644",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 12.2322,
            "range": "± 2.40347",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 27.9279,
            "range": "± 5.52365",
            "unit": "ns",
            "extra": "100 samples\n1112 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 142.383,
            "range": "± 8.09385",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 35.6008,
            "range": "± 102.354",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 187.225,
            "range": "± 12.8539",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 287.107,
            "range": "± 11.2609",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 310.215,
            "range": "± 23.4486",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 25.5883,
            "range": "± 3.70843",
            "unit": "ns",
            "extra": "100 samples\n1215 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 39.5084,
            "range": "± 5.15929",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 10.8296,
            "range": "± 67.6477",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 119.659,
            "range": "± 10.8925",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 255.836,
            "range": "± 8.06629",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 126.904,
            "range": "± 15.1728",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1063.1399999999999,
            "range": "± 72555",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.7347,
            "range": "± 261.19",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 7.36313,
            "range": "± 947.9",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.77519,
            "range": "± 262.052",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.93778,
            "range": "± 586.991",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.9481,
            "range": "± 303.197",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.43588,
            "range": "± 355.1",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.32196,
            "range": "± 416.982",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 3.26187,
            "range": "± 353.346",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.54914,
            "range": "± 237.816",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 24.4121,
            "range": "± 3.22801",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 978.693,
            "range": "± 14.1277",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 32.2886,
            "range": "± 5.42114",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1315.58,
            "range": "± 18010.3",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 23.925,
            "range": "± 2.74965",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 276.748,
            "range": "± 14.4055",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1102.09,
            "range": "± 113771",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 1.98306,
            "range": "± 299.212",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 2.22485,
            "range": "± 4.99322",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "a004df5d60a8a730233010c1464dd2283cbef855",
          "message": "[PR 13b] Portable reuse: tests, fuzzer mode, docs (M5.1–M5.5) (#611)\n\nExport every registered function from NirTracer; nautilus-nir-opt --inspect summary; eligibility, bundling and fresh-process image tests; 07 §6 negative scenarios; fuzzer save/load mode (NAUTILUS_FUZZ_SAVE_LOAD=1); fix the canonicalizer's select third-operand renumbering found by that mode; widen the encoded-address check to 52 bits for AArch64; as-built notes and docs.\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01B1U5x5viEedjqiQp6RM8ZX",
          "timestamp": "2026-12-05T18:31:56Z",
          "tree_id": "0181069b8f08b8c28ee2f4534f21d7058e3e6d36",
          "url": "https://github.com/nebulastream/nautilus/commit/a004df5d60a8a730233010c1464dd2283cbef855"
        },
        "date": 1796495851116,
        "tool": "catch2",
        "benches": [
          {
            "name": "comp_mlir_add",
            "value": 2.44239,
            "range": "± 101.266",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.63466,
            "range": "± 118.621",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.44669,
            "range": "± 175.929",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.39432,
            "range": "± 155.34",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 9.16929,
            "range": "± 474.897",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.47275,
            "range": "± 262.683",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 9.23028,
            "range": "± 586.451",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.32522,
            "range": "± 190.287",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.86759,
            "range": "± 329.979",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.62449,
            "range": "± 255.143",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.06188,
            "range": "± 146.191",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 21.1929,
            "range": "± 404.944",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.75657,
            "range": "± 376.393",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 54.7049,
            "range": "± 1.26673",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.70376,
            "range": "± 307.639",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 53.6463,
            "range": "± 1.31288",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 23.9051,
            "range": "± 393.72",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 19.0377,
            "range": "± 769.944",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 18.9648,
            "range": "± 539.545",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 19.4716,
            "range": "± 817.913",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 18.5125,
            "range": "± 554.373",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 18.6879,
            "range": "± 582.601",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 18.7921,
            "range": "± 802.649",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 18.0127,
            "range": "± 525.449",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 17.7603,
            "range": "± 742.933",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 18.6851,
            "range": "± 675.212",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 18.5138,
            "range": "± 608.597",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 20.0819,
            "range": "± 873.891",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 40.5259,
            "range": "± 914.987",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 21.6431,
            "range": "± 745.285",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 49.6313,
            "range": "± 946.063",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 21.351,
            "range": "± 844.644",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 41.2681,
            "range": "± 1.08504",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 169.003,
            "range": "± 2.70568",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.12267,
            "range": "± 290.576",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.40612,
            "range": "± 647.751",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.4738,
            "range": "± 1.2227",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.38456,
            "range": "± 607.557",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.64909,
            "range": "± 717.314",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.49715,
            "range": "± 585.631",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.59497,
            "range": "± 708.297",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.40964,
            "range": "± 698.628",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.65317,
            "range": "± 512.368",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.73225,
            "range": "± 529.321",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 24.1982,
            "range": "± 3.45083",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 236.133,
            "range": "± 7.41651",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 30.9858,
            "range": "± 3.81068",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 338.147,
            "range": "± 8.81213",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 24.5083,
            "range": "± 3.3547",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 244.309,
            "range": "± 9.14002",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 961.636,
            "range": "± 17.0312",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 17.6655,
            "range": "± 4.21034",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 25.8389,
            "range": "± 7.80306",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 34.0058,
            "range": "± 8.70406",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 26.5521,
            "range": "± 8.28895",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 33.2981,
            "range": "± 7.22288",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 31.1507,
            "range": "± 9.95188",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 29.8533,
            "range": "± 7.6725",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 23.4496,
            "range": "± 7.54616",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 27.8792,
            "range": "± 8.52287",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 27.7548,
            "range": "± 8.81463",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 52.2488,
            "range": "± 9.24222",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 371.047,
            "range": "± 15.5098",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 71.5936,
            "range": "± 11.7189",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 562.74,
            "range": "± 17.5402",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 54.8492,
            "range": "± 10.7533",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 357.965,
            "range": "± 14.0714",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.09732,
            "range": "± 101.083",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1157.33,
            "range": "± 146782",
            "unit": "ns",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.99627,
            "range": "± 238.862",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.86174,
            "range": "± 248.58",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.92524,
            "range": "± 183.379",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.19046,
            "range": "± 460.124",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.36267,
            "range": "± 256.006",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.08949,
            "range": "± 245.649",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.64331,
            "range": "± 151.622",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.11228,
            "range": "± 247.353",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.98968,
            "range": "± 221.431",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.66686,
            "range": "± 690.658",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 47.5913,
            "range": "± 8.48259",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.634,
            "range": "± 760.522",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 103.763,
            "range": "± 5.39766",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.72317,
            "range": "± 749.563",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 95.8032,
            "range": "± 10.3583",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 154.87,
            "range": "± 8.97591",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 62.2031,
            "range": "± 18.8149",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 704.181,
            "range": "± 61.8717",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 706.508,
            "range": "± 58.9075",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 18.8293,
            "range": "± 938.006",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 17.4704,
            "range": "± 4.84888",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 94.1624,
            "range": "± 20.1141",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.47794,
            "range": "± 80.4227",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.46891,
            "range": "± 79.4296",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 19.126,
            "range": "± 546.401",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 37.6475,
            "range": "± 14.0425",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.04985,
            "range": "± 221.491",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.75412,
            "range": "± 226.581",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 46.3016,
            "range": "± 8.83082",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.31498,
            "range": "± 207.211",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.82968,
            "range": "± 97.3516",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 992.92,
            "range": "± 94.4339",
            "unit": "ns",
            "extra": "100 samples\n19 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.48558,
            "range": "± 270.938",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.92934,
            "range": "± 1.07414",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.52918,
            "range": "± 314.114",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.51872,
            "range": "± 616.082",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.69571,
            "range": "± 373.133",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.20354,
            "range": "± 332.256",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.14916,
            "range": "± 490.6",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.97235,
            "range": "± 401.681",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.33584,
            "range": "± 435.531",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 24.4528,
            "range": "± 3.49856",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 982.664,
            "range": "± 13.0923",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 29.901,
            "range": "± 2.89626",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1353.41,
            "range": "± 148260",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 23.8577,
            "range": "± 3.10156",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 266.601,
            "range": "± 19.534",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1065.45,
            "range": "± 93269.7",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 26.4029,
            "range": "± 1.81433",
            "unit": "ns",
            "extra": "100 samples\n713 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 168.483,
            "range": "± 7.34635",
            "unit": "ns",
            "extra": "100 samples\n6239 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 4.50009,
            "range": "± 0.99118",
            "unit": "ns",
            "extra": "100 samples\n4597 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 32.426,
            "range": "± 3.75359",
            "unit": "ns",
            "extra": "100 samples\n568 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 3.83077,
            "range": "± 0.317125",
            "unit": "ns",
            "extra": "100 samples\n6282 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 8.91488,
            "range": "± 1.0741",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.62941,
            "range": "± 73.0623",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 1010.24,
            "range": "± 43227.3",
            "unit": "ns",
            "extra": "100 samples\n26 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 21.5877,
            "range": "± 2.78726",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 8.80843,
            "range": "± 983.365",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 5.09711,
            "range": "± 1.02993",
            "unit": "ns",
            "extra": "100 samples\n4082 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 80.5554,
            "range": "± 6.16374",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 18.1697,
            "range": "± 562.157",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 110.079,
            "range": "± 98.8547",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 59.5872,
            "range": "± 7.72523",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 149.475,
            "range": "± 36.6439",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.92067,
            "range": "± 0.0600438",
            "unit": "ns",
            "extra": "100 samples\n5798 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 6.75478,
            "range": "± 1.00753",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.75425,
            "range": "± 13.8355",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 3.82928,
            "range": "± 661.774",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 17.6755,
            "range": "± 1.45445",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 12.7519,
            "range": "± 1.56331",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 29.6068,
            "range": "± 2.18497",
            "unit": "ns",
            "extra": "100 samples\n631 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 151.111,
            "range": "± 9.66589",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 40.7204,
            "range": "± 897.23",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 201.732,
            "range": "± 13.223",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 224.755,
            "range": "± 10.5023",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 375.971,
            "range": "± 9.4212",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 26.2005,
            "range": "± 3.01548",
            "unit": "ns",
            "extra": "100 samples\n720 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 57.5094,
            "range": "± 4.76495",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 12.3813,
            "range": "± 94.7026",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 109.205,
            "range": "± 6.6221",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 208.079,
            "range": "± 40.803",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 139.903,
            "range": "± 7.9886",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "d97821c8517d29419b3a6f69a55d24e27460acf9",
          "message": "Keep the input of a shared scaled index alive in AsmJit address adds (#612)",
          "timestamp": "2026-12-06T20:18:13+01:00",
          "tree_id": "80afe560e3cdb0044b80959d0a79aae6f502c022",
          "url": "https://github.com/nebulastream/nautilus/commit/d97821c8517d29419b3a6f69a55d24e27460acf9"
        },
        "date": 1796584980569,
        "tool": "catch2",
        "benches": [
          {
            "name": "completing_trace_add",
            "value": 785.417,
            "range": "± 61.8116",
            "unit": "ns",
            "extra": "100 samples\n32 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.85692,
            "range": "± 169.695",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.23128,
            "range": "± 589.493",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.87421,
            "range": "± 206.957",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.51892,
            "range": "± 386.124",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.90659,
            "range": "± 229.544",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.40622,
            "range": "± 286.985",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.39756,
            "range": "± 392.445",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.16048,
            "range": "± 229.904",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.73221,
            "range": "± 170.049",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.7562,
            "range": "± 1.87005",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 792.925,
            "range": "± 17.376",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 23.1068,
            "range": "± 2.81163",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1031.97,
            "range": "± 21040.8",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 17.8127,
            "range": "± 2.14604",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 190.144,
            "range": "± 9.93651",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 766.025,
            "range": "± 95.6621",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 926.625,
            "range": "± 76.5179",
            "unit": "ns",
            "extra": "100 samples\n27 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.61314,
            "range": "± 145.972",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.30658,
            "range": "± 202.25",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.61122,
            "range": "± 161.106",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.60178,
            "range": "± 238.888",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.99231,
            "range": "± 179.696",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.72721,
            "range": "± 203.758",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.31058,
            "range": "± 92.1022",
            "unit": "us",
            "extra": "100 samples\n19 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.72579,
            "range": "± 140.219",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.66126,
            "range": "± 142.224",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.33074,
            "range": "± 584.926",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 37.1596,
            "range": "± 2.71115",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.28901,
            "range": "± 731.164",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 78.3632,
            "range": "± 4.30519",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.25441,
            "range": "± 796.823",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 70.6861,
            "range": "± 4.79814",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 109.261,
            "range": "± 8.28365",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 3.29215,
            "range": "± 0.317642",
            "unit": "ns",
            "extra": "100 samples\n8901 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 4.96375,
            "range": "± 223.479",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 2.02005,
            "range": "± 250.723",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 831.348,
            "range": "± 97.1267",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 24.4134,
            "range": "± 1.30116",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.73353,
            "range": "± 755.977",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 3.7766,
            "range": "± 0.342589",
            "unit": "ns",
            "extra": "100 samples\n6835 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 38.9823,
            "range": "± 4.02224",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 9.32786,
            "range": "± 269.704",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 43.2563,
            "range": "± 3.67397",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 26.6844,
            "range": "± 3.87286",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 71.0046,
            "range": "± 6.31989",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.77359,
            "range": "± 0.314861",
            "unit": "ns",
            "extra": "100 samples\n8897 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.26565,
            "range": "± 404.142",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.4578,
            "range": "± 89.0097",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 5.54148,
            "range": "± 357.223",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 22.1274,
            "range": "± 1.73588",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 9.71481,
            "range": "± 1.05686",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 23.7973,
            "range": "± 2.18703",
            "unit": "ns",
            "extra": "100 samples\n1060 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 118.179,
            "range": "± 5.18998",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 28.5951,
            "range": "± 282.414",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 159.227,
            "range": "± 6.26377",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 221.308,
            "range": "± 8.245",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 257.374,
            "range": "± 7.96097",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 21.545,
            "range": "± 1.92936",
            "unit": "ns",
            "extra": "100 samples\n1116 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 29.3083,
            "range": "± 2.46792",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 9.2983,
            "range": "± 124.325",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 104.788,
            "range": "± 5.32935",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 178.842,
            "range": "± 6.01327",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 108.657,
            "range": "± 6.11414",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 56.1428,
            "range": "± 19.5139",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 549.142,
            "range": "± 71.2763",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 549.395,
            "range": "± 71.8226",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 18.2528,
            "range": "± 5.0077",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 14.8519,
            "range": "± 6.36524",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 110.723,
            "range": "± 100.063",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.17797,
            "range": "± 105.16",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.17823,
            "range": "± 103.431",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 18.7743,
            "range": "± 5.19803",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 34.1531,
            "range": "± 18.165",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 1.93411,
            "range": "± 123.103",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.07687,
            "range": "± 134.921",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.26627,
            "range": "± 4.17415",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.5339,
            "range": "± 147.809",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 7.65185,
            "range": "± 3.57059",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.65039,
            "range": "± 3.97874",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 7.44609,
            "range": "± 3.8853",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.21525,
            "range": "± 4.10123",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.42332,
            "range": "± 4.20006",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.17117,
            "range": "± 4.14101",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.66501,
            "range": "± 4.14272",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 17.1729,
            "range": "± 4.66734",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.01463,
            "range": "± 3.48874",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 45.5546,
            "range": "± 6.97794",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.56938,
            "range": "± 139.965",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 44.682,
            "range": "± 6.69385",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 21.1958,
            "range": "± 5.90162",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 18.1514,
            "range": "± 3.87201",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 18.3803,
            "range": "± 3.4433",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 19.1177,
            "range": "± 5.11586",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 18.6464,
            "range": "± 4.95117",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 18.7484,
            "range": "± 4.28754",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 18.7269,
            "range": "± 4.0677",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 18.7382,
            "range": "± 4.7084",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 18.8562,
            "range": "± 5.56113",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 18.656,
            "range": "± 4.64235",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 18.5447,
            "range": "± 4.67535",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 20.081,
            "range": "± 5.06081",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 36.2781,
            "range": "± 5.36407",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 20.5368,
            "range": "± 4.55945",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 43.9511,
            "range": "± 6.76994",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 19.9993,
            "range": "± 4.92345",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 37.0948,
            "range": "± 7.86923",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 139.817,
            "range": "± 5.53967",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.75647,
            "range": "± 211.936",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.57602,
            "range": "± 322.834",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 6.69376,
            "range": "± 755.194",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.53922,
            "range": "± 382.765",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.12794,
            "range": "± 524.487",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.59412,
            "range": "± 363.484",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.25061,
            "range": "± 402.325",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.75825,
            "range": "± 1.24629",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.72865,
            "range": "± 384.28",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.99103,
            "range": "± 260.812",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 17.4185,
            "range": "± 2.15453",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 194.817,
            "range": "± 7.59492",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 22.7405,
            "range": "± 2.59775",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 273.582,
            "range": "± 7.34118",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 17.7809,
            "range": "± 2.13645",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 195.142,
            "range": "± 8.23726",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 887.205,
            "range": "± 8.44978",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 15.355,
            "range": "± 4.89908",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 21.0236,
            "range": "± 5.62494",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 27.2098,
            "range": "± 6.31117",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 21.3941,
            "range": "± 5.71429",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 30.678,
            "range": "± 10.5729",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 217.334,
            "range": "± 1.92415",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 24.0036,
            "range": "± 5.32736",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 19.7212,
            "range": "± 4.9955",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 23.0699,
            "range": "± 6.60148",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 23.1723,
            "range": "± 6.57526",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 46.1231,
            "range": "± 11.3443",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 311.43,
            "range": "± 13.5154",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 65.9547,
            "range": "± 13.0756",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 477.535,
            "range": "± 14.5053",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 48.7703,
            "range": "± 10.6375",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 310.638,
            "range": "± 21.172",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 0.981092,
            "range": "± 0.0223681",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 1.74597,
            "range": "± 89.89",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.38798,
            "range": "± 116.304",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.74281,
            "range": "± 230.364",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.68388,
            "range": "± 212.093",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 41.2296,
            "range": "± 1.82833",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 20.862,
            "range": "± 1.20554",
            "unit": "ns",
            "extra": "100 samples\n1188 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 83.5308,
            "range": "± 5.87578",
            "unit": "ns",
            "extra": "100 samples\n9818 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.26817,
            "range": "± 0.401905",
            "unit": "ns",
            "extra": "100 samples\n7868 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.9502,
            "range": "± 2.054",
            "unit": "ns",
            "extra": "100 samples\n846 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "noreply@anthropic.com",
            "name": "Claude",
            "username": "claude"
          },
          "committer": {
            "email": "noreply@anthropic.com",
            "name": "Claude",
            "username": "claude"
          },
          "distinct": true,
          "id": "af5efc3b515be74f032ac3a798c0209bdbd57fce",
          "message": "Run the edge-arithmetic fuzzer mode in the weekly sweep\n\nThe mode ran only on the 2,000 programs of the smoke corpus. The weekly\ncoverage-guided sweep gets a fourth variant that sets\nNAUTILUS_FUZZ_EDGE_ARITH, so that D10/D11 edge cases are also searched\nfor, not only replayed.\n\nCo-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQvjb61zFgSK3FQfBvU",
          "timestamp": "2026-12-14T21:38:51Z",
          "tree_id": "fdf600b3f4052f40d596a45cbba443600ba410db",
          "url": "https://github.com/nebulastream/nautilus/commit/af5efc3b515be74f032ac3a798c0209bdbd57fce"
        },
        "date": 1797286973961,
        "tool": "catch2",
        "benches": [
          {
            "name": "completing_trace_add",
            "value": 1088.35,
            "range": "± 88311.5",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.69509,
            "range": "± 381.487",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.98065,
            "range": "± 709.295",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.66569,
            "range": "± 241.267",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.73252,
            "range": "± 428.905",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.78639,
            "range": "± 439.253",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.37705,
            "range": "± 359.614",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.65627,
            "range": "± 665.297",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 3.00683,
            "range": "± 352.557",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.61529,
            "range": "± 449.555",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 24.8044,
            "range": "± 2.88122",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 966.061,
            "range": "± 20.324",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 29.1233,
            "range": "± 2.05058",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1257.01,
            "range": "± 32345.799999999996",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 25.0993,
            "range": "± 3.58284",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 255.915,
            "range": "± 16.0331",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1044.89,
            "range": "± 114032",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 25.6049,
            "range": "± 4.72769",
            "unit": "ns",
            "extra": "100 samples\n1200 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.53686,
            "range": "± 0.551927",
            "unit": "ns",
            "extra": "100 samples\n8387 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 4.30268,
            "range": "± 0.717877",
            "unit": "ns",
            "extra": "100 samples\n7722 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 39.4147,
            "range": "± 2.06992",
            "unit": "ns",
            "extra": "100 samples\n779 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.3677,
            "range": "± 154.767",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.54854,
            "range": "± 152.947",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.24045,
            "range": "± 96.1138",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.12226,
            "range": "± 181.171",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 9.15965,
            "range": "± 815.757",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.10183,
            "range": "± 239.392",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 8.64379,
            "range": "± 329.93",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.17772,
            "range": "± 87.2338",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.72998,
            "range": "± 209.069",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.41988,
            "range": "± 152.943",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.06161,
            "range": "± 134.397",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 21.9275,
            "range": "± 354.699",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.01154,
            "range": "± 142.933",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 16.0687,
            "range": "± 306.445",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.9777,
            "range": "± 279.168",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 15.0888,
            "range": "± 641.525",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 26.2956,
            "range": "± 1.28227",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 21.3524,
            "range": "± 547.387",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 21.8264,
            "range": "± 508.645",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 22.6788,
            "range": "± 1.68606",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 21.6983,
            "range": "± 473.482",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 22.0413,
            "range": "± 1.04096",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 21.9655,
            "range": "± 597.021",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 21.8524,
            "range": "± 443.599",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 21.8067,
            "range": "± 899.707",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 21.8885,
            "range": "± 1.13586",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 21.7977,
            "range": "± 608.124",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 23.4225,
            "range": "± 464.844",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 44.2183,
            "range": "± 691.746",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 24.3786,
            "range": "± 525.838",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 53.4599,
            "range": "± 1.05843",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 23.3766,
            "range": "± 465.807",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 44.5999,
            "range": "± 743.249",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 174.347,
            "range": "± 2.46328",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.22349,
            "range": "± 158.47",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.57699,
            "range": "± 401.986",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.48817,
            "range": "± 985.09",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.63463,
            "range": "± 542.998",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.62577,
            "range": "± 782.411",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.70327,
            "range": "± 637.423",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.55675,
            "range": "± 520.223",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.4866,
            "range": "± 820.54",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.83796,
            "range": "± 776.529",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 4.02565,
            "range": "± 544.13",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 23.5861,
            "range": "± 3.68454",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 239.338,
            "range": "± 8.34296",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 28.8451,
            "range": "± 3.65672",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 326.945,
            "range": "± 12.2785",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 22.9678,
            "range": "± 2.94426",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 240.823,
            "range": "± 15.5938",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1068.3400000000001,
            "range": "± 10817.5",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 24.4145,
            "range": "± 4.60685",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 33.3988,
            "range": "± 5.07718",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 47.0429,
            "range": "± 9.60803",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 37.1391,
            "range": "± 7.64917",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 47.406,
            "range": "± 9.53518",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 43.6222,
            "range": "± 9.89874",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 42.4903,
            "range": "± 9.62362",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 29.1923,
            "range": "± 4.85472",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 39.5726,
            "range": "± 8.27685",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 40.0593,
            "range": "± 9.21093",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 68.1817,
            "range": "± 10.1134",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 413.149,
            "range": "± 83.7569",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 90.8218,
            "range": "± 13.5954",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 605.136,
            "range": "± 17.1323",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 70.2405,
            "range": "± 10.822",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 383.404,
            "range": "± 15.9945",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.26718,
            "range": "± 41.8143",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.17136,
            "range": "± 0.423832",
            "unit": "ns",
            "extra": "100 samples\n8455 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.7927,
            "range": "± 1.03921",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.91829,
            "range": "± 22.7189",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 932.905,
            "range": "± 42.6106",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 28.3002,
            "range": "± 2.01812",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.71526,
            "range": "± 496.544",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 5.80706,
            "range": "± 1.09964",
            "unit": "ns",
            "extra": "100 samples\n6106 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 46.9608,
            "range": "± 7.03154",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 11.3572,
            "range": "± 1.19179",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 52.7531,
            "range": "± 7.18181",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 36.0002,
            "range": "± 6.91573",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 105.385,
            "range": "± 16.2818",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.621,
            "range": "± 0.875054",
            "unit": "ns",
            "extra": "100 samples\n8459 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.93951,
            "range": "± 477.881",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.73767,
            "range": "± 85.417",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 6.40475,
            "range": "± 714.553",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 25.7681,
            "range": "± 2.80624",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 12.0216,
            "range": "± 2.15909",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 31.4495,
            "range": "± 3.16822",
            "unit": "ns",
            "extra": "100 samples\n950 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 142.985,
            "range": "± 7.29289",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 36.2744,
            "range": "± 430.675",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 182.549,
            "range": "± 8.97656",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 297.947,
            "range": "± 15.8672",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 306.9,
            "range": "± 19.0291",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 25.9867,
            "range": "± 4.14142",
            "unit": "ns",
            "extra": "100 samples\n1180 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 39.5704,
            "range": "± 5.43326",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 10.8486,
            "range": "± 330.955",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 164.556,
            "range": "± 63.7619",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 257.365,
            "range": "± 9.4697",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 128.099,
            "range": "± 17.5332",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.2343,
            "range": "± 508.025",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.82736,
            "range": "± 479.147",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 50.1195,
            "range": "± 1.9762",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.91828,
            "range": "± 130.681",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.68824,
            "range": "± 98.4108",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1298.91,
            "range": "± 124409",
            "unit": "ns",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.13871,
            "range": "± 160.733",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.27783,
            "range": "± 497.06",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.11758,
            "range": "± 161.185",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.48628,
            "range": "± 305.855",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.80823,
            "range": "± 301.64",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.32377,
            "range": "± 203.844",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.75388,
            "range": "± 126.182",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.32564,
            "range": "± 251.522",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.16988,
            "range": "± 168.522",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.74977,
            "range": "± 734.254",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 53.6449,
            "range": "± 3.72715",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.8268,
            "range": "± 1.13707",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 115.886,
            "range": "± 7.71631",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.93136,
            "range": "± 1.06797",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 104.823,
            "range": "± 7.08363",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 139.635,
            "range": "± 19.6305",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 100.045,
            "range": "± 104.77",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 689.764,
            "range": "± 57.4005",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 690.72,
            "range": "± 62.8982",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 22.4504,
            "range": "± 6.4217",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 24.4884,
            "range": "± 6.20683",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 145.141,
            "range": "± 97.4022",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 2.01535,
            "range": "± 5.06155",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 2.01601,
            "range": "± 4.99342",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 22.66,
            "range": "± 4.75509",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 60.6775,
            "range": "± 14.0852",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "991623bcd6163ac3788dd8262bfaa4a40760724c",
          "message": "Speed up the code of the asmjit, tbc and cpp backends at the same compile latency (#630)",
          "timestamp": "2026-12-23T09:59:06+01:00",
          "tree_id": "e819189bc22c54e260202ff612e7d2d9d1565af2",
          "url": "https://github.com/nebulastream/nautilus/commit/991623bcd6163ac3788dd8262bfaa4a40760724c"
        },
        "date": 1798017121194,
        "tool": "catch2",
        "benches": [
          {
            "name": "exec_mlir_add",
            "value": 2.35136,
            "range": "± 0.396532",
            "unit": "ns",
            "extra": "100 samples\n11098 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.99389,
            "range": "± 981.283",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.38732,
            "range": "± 57.8937",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 812.484,
            "range": "± 128.686",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 13.3863,
            "range": "± 3.01415",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.37567,
            "range": "± 979.892",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.46862,
            "range": "± 0.271219",
            "unit": "ns",
            "extra": "100 samples\n9387 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 4.97749,
            "range": "± 326.404",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 1.94449,
            "range": "± 14.4668",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.45598,
            "range": "± 234.581",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 11.2719,
            "range": "± 1.10017",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 8.34362,
            "range": "± 653.51",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.08169,
            "range": "± 0.205017",
            "unit": "ns",
            "extra": "100 samples\n11056 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.93666,
            "range": "± 196.984",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.9332,
            "range": "± 12.3955",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.66389,
            "range": "± 196.038",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 11.0359,
            "range": "± 658.917",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.51785,
            "range": "± 594.635",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 18.7887,
            "range": "± 0.882112",
            "unit": "ns",
            "extra": "100 samples\n1203 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 57.2334,
            "range": "± 2.82513",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 13.2916,
            "range": "± 45.5141",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 98.1637,
            "range": "± 4.00718",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 154.358,
            "range": "± 4.48567",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 149.158,
            "range": "± 5.11834",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 16.0147,
            "range": "± 0.831182",
            "unit": "ns",
            "extra": "100 samples\n1410 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 43.2917,
            "range": "± 2.30657",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 7.31088,
            "range": "± 46.8656",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 72.0685,
            "range": "± 4.20622",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 156.849,
            "range": "± 4.1754",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 77.8413,
            "range": "± 6.90004",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 16.7662,
            "range": "± 1.02712",
            "unit": "ns",
            "extra": "100 samples\n1342 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.03091,
            "range": "± 0.356409",
            "unit": "ns",
            "extra": "100 samples\n10998 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.36972,
            "range": "± 0.426068",
            "unit": "ns",
            "extra": "100 samples\n9757 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 25.882,
            "range": "± 1.51522",
            "unit": "ns",
            "extra": "100 samples\n873 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.38777,
            "range": "± 213.441",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.67195,
            "range": "± 128.807",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 58.8507,
            "range": "± 45.6123",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 697.889,
            "range": "± 53.6384",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 703.022,
            "range": "± 69.5399",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 13.1564,
            "range": "± 377.772",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 9.80951,
            "range": "± 2.43454",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 64.2817,
            "range": "± 28.7502",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.37913,
            "range": "± 127.167",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.46255,
            "range": "± 858.953",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 14.1776,
            "range": "± 441.302",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 15.8965,
            "range": "± 5.12532",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.22736,
            "range": "± 123.733",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.3657,
            "range": "± 137.787",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.1952,
            "range": "± 846.214",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.93263,
            "range": "± 931.566",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.80511,
            "range": "± 807.186",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.57767,
            "range": "± 815.076",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.75926,
            "range": "± 850.443",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.15941,
            "range": "± 824.39",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.26934,
            "range": "± 165.165",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.02451,
            "range": "± 167.959",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.40538,
            "range": "± 148.945",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.8714,
            "range": "± 184.53",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.62249,
            "range": "± 141.4",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 40.3345,
            "range": "± 322.701",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.6307,
            "range": "± 795.138",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 39.5775,
            "range": "± 791.034",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.8102,
            "range": "± 711.966",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 13.1273,
            "range": "± 984.463",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.1786,
            "range": "± 122.481",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.7216,
            "range": "± 345.253",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 13.3326,
            "range": "± 701.297",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.4989,
            "range": "± 467.727",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.3652,
            "range": "± 416.113",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.6089,
            "range": "± 952.748",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.3955,
            "range": "± 787.036",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.4943,
            "range": "± 385.356",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.6075,
            "range": "± 739.357",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.9152,
            "range": "± 907.746",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 29.7261,
            "range": "± 1.08707",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 15.4001,
            "range": "± 491.768",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 36.9085,
            "range": "± 743.265",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.966,
            "range": "± 849.014",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 28.9138,
            "range": "± 877.893",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 121.668,
            "range": "± 1.94468",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.74284,
            "range": "± 241.093",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.67308,
            "range": "± 300.94",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.22128,
            "range": "± 929.238",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.64824,
            "range": "± 323.279",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.59036,
            "range": "± 539.991",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.81578,
            "range": "± 281.07",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.79586,
            "range": "± 583.436",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.86312,
            "range": "± 462.854",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.01341,
            "range": "± 371.551",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.05801,
            "range": "± 190.343",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 19.5714,
            "range": "± 1.92121",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 193.878,
            "range": "± 6.90531",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 24.6866,
            "range": "± 1.54529",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 286.529,
            "range": "± 31.6499",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.5334,
            "range": "± 1.74242",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 198.778,
            "range": "± 6.94546",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 884.439,
            "range": "± 11.4654",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.68181,
            "range": "± 2.59656",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 12.245,
            "range": "± 2.62088",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 18.448,
            "range": "± 4.26161",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 12.5939,
            "range": "± 2.91888",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 17.4492,
            "range": "± 3.31817",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 14.3212,
            "range": "± 3.26222",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 14.8505,
            "range": "± 3.78118",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 12.3781,
            "range": "± 2.54745",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 13.7615,
            "range": "± 3.22452",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 14.1378,
            "range": "± 5.01174",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 33.5162,
            "range": "± 7.32898",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 277.218,
            "range": "± 10.7962",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 46.6709,
            "range": "± 8.48602",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 415.629,
            "range": "± 14.3856",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 32.9294,
            "range": "± 5.04612",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 259.57,
            "range": "± 12.7484",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 0.855574,
            "range": "± 0.011549400000000001",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 713.383,
            "range": "± 49.5675",
            "unit": "ns",
            "extra": "100 samples\n32 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.91098,
            "range": "± 174.662",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.0101,
            "range": "± 826.253",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.88884,
            "range": "± 266.956",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.22745,
            "range": "± 249.946",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.91005,
            "range": "± 316.215",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.36864,
            "range": "± 270.249",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.00945,
            "range": "± 187.97",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 1.99128,
            "range": "± 179.632",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.714,
            "range": "± 140.744",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.5577,
            "range": "± 1.16557",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 646.839,
            "range": "± 16.4216",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 21.1449,
            "range": "± 1.36564",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 879.702,
            "range": "± 16.7889",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 17.4005,
            "range": "± 5.08132",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 194.809,
            "range": "± 21.7462",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 800.103,
            "range": "± 60.2482",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 782.333,
            "range": "± 46.5921",
            "unit": "ns",
            "extra": "100 samples\n30 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.36726,
            "range": "± 110.352",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.02836,
            "range": "± 127.913",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.39331,
            "range": "± 144.874",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.38526,
            "range": "± 254.742",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.75842,
            "range": "± 122.454",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.51522,
            "range": "± 94.3961",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.11069,
            "range": "± 81.308",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.55729,
            "range": "± 141.637",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.46521,
            "range": "± 113.409",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 3.97268,
            "range": "± 283.035",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 32.6754,
            "range": "± 1.97838",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.59106,
            "range": "± 752.011",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 76.2006,
            "range": "± 3.41063",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.33371,
            "range": "± 537.878",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 70.7814,
            "range": "± 5.50809",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 117.815,
            "range": "± 12.2393",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.74148,
            "range": "± 225.1",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.44341,
            "range": "± 213.359",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 31.7126,
            "range": "± 2.81884",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "2773769a666e5e8c92e2ccf4623f0ba9be181d74",
          "message": "[PR 15] C API with structured control flow (M5.8) (#631)",
          "timestamp": "2026-12-23T15:21:17+01:00",
          "tree_id": "614236af2c6efd3242928314c4ab3e6a022181e5",
          "url": "https://github.com/nebulastream/nautilus/commit/2773769a666e5e8c92e2ccf4623f0ba9be181d74"
        },
        "date": 1798036932165,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 4.90327,
            "range": "± 107.112",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.7896,
            "range": "± 73.5166",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 53.6601,
            "range": "± 5.61953",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1179.1499999999999,
            "range": "± 117020",
            "unit": "ns",
            "extra": "100 samples\n27 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.96337,
            "range": "± 137.577",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.85341,
            "range": "± 228.567",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.9601,
            "range": "± 149.833",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.28355,
            "range": "± 462.819",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.4927,
            "range": "± 261.411",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.13882,
            "range": "± 287.044",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.63358,
            "range": "± 149.216",
            "unit": "us",
            "extra": "100 samples\n20 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.13669,
            "range": "± 185.234",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.02391,
            "range": "± 151.344",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.50114,
            "range": "± 424.166",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 48.3116,
            "range": "± 3.2017",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.6538,
            "range": "± 869.058",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 101.234,
            "range": "± 6.91278",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.34735,
            "range": "± 840.776",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 91.9569,
            "range": "± 6.7776",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 140.805,
            "range": "± 7.65045",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 79.9347,
            "range": "± 82.4266",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 713.958,
            "range": "± 69.9285",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 712.333,
            "range": "± 69.7406",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.50267,
            "range": "± 113.614",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.68458,
            "range": "± 129.399",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.39386,
            "range": "± 105.834",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.30568,
            "range": "± 138.626",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 8.97407,
            "range": "± 188.688",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.2203,
            "range": "± 199.781",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 8.74902,
            "range": "± 197.33",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.34327,
            "range": "± 105.41",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.931,
            "range": "± 174.359",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.60188,
            "range": "± 147.889",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.24381,
            "range": "± 229.633",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 21.2714,
            "range": "± 245.307",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.22167,
            "range": "± 186.244",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 16.4024,
            "range": "± 593.374",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.13017,
            "range": "± 201.655",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 15.3774,
            "range": "± 315.217",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 26.1626,
            "range": "± 291.878",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 23.1192,
            "range": "± 529.081",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 24.6757,
            "range": "± 759.832",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 24.2576,
            "range": "± 553.458",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 23.2573,
            "range": "± 325.275",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 23.8912,
            "range": "± 485.728",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 23.6078,
            "range": "± 395.922",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 24.5377,
            "range": "± 671.395",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 24.4803,
            "range": "± 678.409",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 24.0983,
            "range": "± 527.082",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 24.7124,
            "range": "± 2.32819",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 25.971,
            "range": "± 538.262",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 46.4465,
            "range": "± 413.569",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 26.9262,
            "range": "± 480.834",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 55.5588,
            "range": "± 483.834",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 26.4604,
            "range": "± 508.955",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 46.9266,
            "range": "± 768.638",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 178.272,
            "range": "± 1.3776",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.20928,
            "range": "± 164.683",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.47411,
            "range": "± 386.801",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.75783,
            "range": "± 1.30375",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.4182,
            "range": "± 411.767",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.57133,
            "range": "± 624.247",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.58515,
            "range": "± 505.486",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.39968,
            "range": "± 491.379",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.38668,
            "range": "± 413.058",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.70579,
            "range": "± 406.167",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.80034,
            "range": "± 339.517",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 22.8978,
            "range": "± 2.53618",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 250.857,
            "range": "± 7.99599",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 29.4165,
            "range": "± 3.54744",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 348.501,
            "range": "± 10.5425",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 22.7041,
            "range": "± 2.60166",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 252.612,
            "range": "± 9.4984",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1015.8100000000001,
            "range": "± 47106.9",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 19.843,
            "range": "± 6.76739",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 26.4161,
            "range": "± 6.58246",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 34.5134,
            "range": "± 8.04483",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 26.872,
            "range": "± 7.96806",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 34.4938,
            "range": "± 7.45281",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 33.3392,
            "range": "± 10.1204",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 29.8708,
            "range": "± 6.726",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 23.9444,
            "range": "± 5.69543",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 28.54,
            "range": "± 7.45889",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 28.692,
            "range": "± 7.04731",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 59.6238,
            "range": "± 13.0142",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 399.774,
            "range": "± 16.0276",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 84.2934,
            "range": "± 13.5273",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 620.023,
            "range": "± 21.4315",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 63.2507,
            "range": "± 14.1012",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 400.729,
            "range": "± 15.7042",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.26018,
            "range": "± 13.6052",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1008.72,
            "range": "± 72235.1",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.46735,
            "range": "± 241.922",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.43215,
            "range": "± 1.06899",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.50486,
            "range": "± 250.688",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.34536,
            "range": "± 419.068",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.65922,
            "range": "± 294.924",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.15162,
            "range": "± 306.707",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.21633,
            "range": "± 358.753",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.87746,
            "range": "± 301.211",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.25771,
            "range": "± 196.836",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 24.045,
            "range": "± 3.18704",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 1051.48,
            "range": "± 19147.2",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 29.5514,
            "range": "± 2.89841",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1357.87,
            "range": "± 20112.4",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 23.5009,
            "range": "± 3.10838",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 272.323,
            "range": "± 16.8362",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1096.77,
            "range": "± 121589",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.30423,
            "range": "± 145.148",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.79588,
            "range": "± 121.205",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 26.0262,
            "range": "± 2.17994",
            "unit": "ns",
            "extra": "100 samples\n1213 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.58762,
            "range": "± 0.444217",
            "unit": "ns",
            "extra": "100 samples\n8917 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.87694,
            "range": "± 0.264528",
            "unit": "ns",
            "extra": "100 samples\n8093 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 41.7207,
            "range": "± 4.06535",
            "unit": "ns",
            "extra": "100 samples\n762 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.20854,
            "range": "± 0.407751",
            "unit": "ns",
            "extra": "100 samples\n8918 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 6.49777,
            "range": "± 515.656",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 2.19769,
            "range": "± 269.388",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 1078.43,
            "range": "± 113303",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 31.392,
            "range": "± 1.82604",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 8.89208,
            "range": "± 880.998",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.22789,
            "range": "± 0.635226",
            "unit": "ns",
            "extra": "100 samples\n8072 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.9034,
            "range": "± 436.574",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 3.2519,
            "range": "± 115.357",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 24.8176,
            "range": "± 3.47561",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 29.6542,
            "range": "± 2.31019",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 20.3652,
            "range": "± 2.08496",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.57459,
            "range": "± 0.369297",
            "unit": "ns",
            "extra": "100 samples\n8916 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 5.58409,
            "range": "± 706.751",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 3.00349,
            "range": "± 46.7626",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 7.17236,
            "range": "± 679.264",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 28.769,
            "range": "± 2.6884",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 12.675,
            "range": "± 2.36427",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 30.7336,
            "range": "± 1.98791",
            "unit": "ns",
            "extra": "100 samples\n1044 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 110.872,
            "range": "± 8.05538",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 20.9919,
            "range": "± 84.961",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 167.93,
            "range": "± 10.4919",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 236.455,
            "range": "± 8.53963",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 224.97,
            "range": "± 9.41026",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 27.7446,
            "range": "± 1.96176",
            "unit": "ns",
            "extra": "100 samples\n1144 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 32.2821,
            "range": "± 2.34563",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 7.80807,
            "range": "± 47.0899",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 127.235,
            "range": "± 6.35137",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 223.987,
            "range": "± 8.13325",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 131.012,
            "range": "± 7.24328",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "ac1d62745e74a0028afc471a647a61be6ea6d782",
          "message": "[PR 17] GPU plugin on NIR: CUDA and Metal kernels, runtime, memory, emulator (M7) (#632)",
          "timestamp": "2026-12-23T18:13:05+01:00",
          "tree_id": "95fb6ce8384bb635319aa0aa9f6812012e425d6e",
          "url": "https://github.com/nebulastream/nautilus/commit/ac1d62745e74a0028afc471a647a61be6ea6d782"
        },
        "date": 1798046801611,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.7286,
            "range": "± 45.4043",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.67189,
            "range": "± 39.7455",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 41.5704,
            "range": "± 2.77698",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.72694,
            "range": "± 159.471",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.41374,
            "range": "± 128.369",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1585.66,
            "range": "± 111455",
            "unit": "ns",
            "extra": "100 samples\n26 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.64606,
            "range": "± 220.103",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.88008,
            "range": "± 357.958",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.63621,
            "range": "± 193.898",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.66608,
            "range": "± 272.139",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.98991,
            "range": "± 208.837",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.78872,
            "range": "± 267.234",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.30066,
            "range": "± 103.497",
            "unit": "us",
            "extra": "100 samples\n19 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.74279,
            "range": "± 158.055",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.66979,
            "range": "± 160.713",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.55301,
            "range": "± 593.717",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 40.8843,
            "range": "± 7.45249",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.69378,
            "range": "± 1.09341",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 84.1316,
            "range": "± 5.58383",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.40744,
            "range": "± 853.202",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 74.6268,
            "range": "± 4.31098",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 114.68,
            "range": "± 20.3652",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 3.24898,
            "range": "± 0.222253",
            "unit": "ns",
            "extra": "100 samples\n8896 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.06511,
            "range": "± 511.403",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 2.09802,
            "range": "± 262.439",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 826.951,
            "range": "± 56.6558",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 24.4382,
            "range": "± 1.45796",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.83963,
            "range": "± 756.519",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 3.25056,
            "range": "± 0.144748",
            "unit": "ns",
            "extra": "100 samples\n8058 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 4.6958,
            "range": "± 520.491",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.51362,
            "range": "± 127.782",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 19.5976,
            "range": "± 2.29514",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 23.4518,
            "range": "± 2.4762",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 16.0975,
            "range": "± 1.71302",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.72814,
            "range": "± 0.0157744",
            "unit": "ns",
            "extra": "100 samples\n8891 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.27199,
            "range": "± 467.559",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.37832,
            "range": "± 123.557",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 5.70044,
            "range": "± 796.613",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 22.33,
            "range": "± 1.87153",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 9.66269,
            "range": "± 1.06858",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 23.7355,
            "range": "± 2.15857",
            "unit": "ns",
            "extra": "100 samples\n1023 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 84.4092,
            "range": "± 5.2914",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 16.2799,
            "range": "± 48.4626",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 125.05,
            "range": "± 5.9907",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 189.446,
            "range": "± 8.37242",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 174.038,
            "range": "± 6.23279",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 22.3454,
            "range": "± 2.45994",
            "unit": "ns",
            "extra": "100 samples\n1096 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 24.9564,
            "range": "± 1.29322",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 6.07754,
            "range": "± 23.4527",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 100.135,
            "range": "± 4.99747",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 175.167,
            "range": "± 7.74883",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 100.953,
            "range": "± 5.32993",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 60.0462,
            "range": "± 25.4951",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 551.504,
            "range": "± 71.6841",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 551.097,
            "range": "± 72.0069",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 20.2781,
            "range": "± 2.93032",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 14.4075,
            "range": "± 6.5682",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 93.1288,
            "range": "± 75.7078",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.62048,
            "range": "± 4.23824",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.18814,
            "range": "± 99.7618",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 22.0672,
            "range": "± 5.40134",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 32.948,
            "range": "± 18.9292",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 20.9584,
            "range": "± 0.735067",
            "unit": "ns",
            "extra": "100 samples\n1158 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.74762,
            "range": "± 0.212674",
            "unit": "ns",
            "extra": "100 samples\n8877 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.03828,
            "range": "± 0.310816",
            "unit": "ns",
            "extra": "100 samples\n8092 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 31.7728,
            "range": "± 2.32012",
            "unit": "ns",
            "extra": "100 samples\n760 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 870.735,
            "range": "± 120.813",
            "unit": "ns",
            "extra": "100 samples\n30 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.96082,
            "range": "± 204.273",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.13968,
            "range": "± 745.174",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.95079,
            "range": "± 212.737",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.42914,
            "range": "± 410.704",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.25007,
            "range": "± 640.797",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.47,
            "range": "± 292.782",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.35358,
            "range": "± 421.169",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.28684,
            "range": "± 247.877",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.90329,
            "range": "± 298.678",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.4622,
            "range": "± 2.40512",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 814.198,
            "range": "± 13.9405",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 22.5196,
            "range": "± 2.45757",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1063.92,
            "range": "± 19651.800000000003",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.5583,
            "range": "± 2.95356",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 213.529,
            "range": "± 16.4109",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 817.093,
            "range": "± 100.679",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 1.94863,
            "range": "± 121.575",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.08623,
            "range": "± 134.967",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 1.86928,
            "range": "± 112.433",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.02509,
            "range": "± 4.22437",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 7.98329,
            "range": "± 3.81172",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.27476,
            "range": "± 168.653",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 7.53551,
            "range": "± 3.97761",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 1.82414,
            "range": "± 117.008",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.03956,
            "range": "± 155.928",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 2.78418,
            "range": "± 144.245",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.67045,
            "range": "± 3.99709",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 17.3702,
            "range": "± 4.78063",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.67676,
            "range": "± 140.536",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 44.858,
            "range": "± 4.24219",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.59501,
            "range": "± 139.334",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 44.7239,
            "range": "± 7.31711",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 20.7638,
            "range": "± 3.76854",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 18.4276,
            "range": "± 4.47231",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 18.5702,
            "range": "± 3.50639",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 19.2982,
            "range": "± 4.51395",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 18.8236,
            "range": "± 5.66186",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 19.1688,
            "range": "± 5.38828",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 18.9588,
            "range": "± 4.90008",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 18.6024,
            "range": "± 3.41323",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 18.7651,
            "range": "± 4.9812",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 18.7648,
            "range": "± 4.75954",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 18.7505,
            "range": "± 5.28604",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 20.5285,
            "range": "± 4.70425",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 36.467,
            "range": "± 4.15068",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 20.8952,
            "range": "± 3.7688",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 44.5061,
            "range": "± 6.79415",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 21.468,
            "range": "± 12.8078",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 36.9117,
            "range": "± 3.7602",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 141.344,
            "range": "± 8.12213",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.68458,
            "range": "± 166.412",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.35565,
            "range": "± 301.208",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 6.55765,
            "range": "± 715.294",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.36585,
            "range": "± 338.634",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.08816,
            "range": "± 545.593",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.5238,
            "range": "± 341.691",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.18788,
            "range": "± 482.92",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.06268,
            "range": "± 345.018",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.55032,
            "range": "± 335.564",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.91124,
            "range": "± 281.554",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 17.7609,
            "range": "± 1.98327",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 195.706,
            "range": "± 10.3379",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 22.6331,
            "range": "± 2.65297",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 265.366,
            "range": "± 7.37421",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 17.7947,
            "range": "± 2.06782",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 194.814,
            "range": "± 6.85615",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 894.754,
            "range": "± 6.49268",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 15.9291,
            "range": "± 5.54745",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 21.1451,
            "range": "± 6.33676",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 30.2651,
            "range": "± 10.5335",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 21.62,
            "range": "± 5.94671",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 28.1898,
            "range": "± 6.64905",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 27.6395,
            "range": "± 11.3582",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 117.487,
            "range": "± 931.523",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 19.4718,
            "range": "± 5.03639",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 25.178,
            "range": "± 10.4449",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 177.076,
            "range": "± 1.54373",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 46.1465,
            "range": "± 11.0255",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 313.519,
            "range": "± 13.8218",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 64.0966,
            "range": "± 12.5143",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 474.366,
            "range": "± 15.0878",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 48.5912,
            "range": "± 10.9625",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 736.05,
            "range": "± 4.23898",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 0.9743830000000001,
            "range": "± 0.0231466",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "71b6ecdda94f6712c739e055ab8cd473dfc443c1",
          "message": "Speed up the code of the mlir backend and compile helpers once (#636)",
          "timestamp": "2026-12-23T22:35:35+01:00",
          "tree_id": "07af999736b70e2398f85eeb70602d7dbec6252e",
          "url": "https://github.com/nebulastream/nautilus/commit/71b6ecdda94f6712c739e055ab8cd473dfc443c1"
        },
        "date": 1798062045785,
        "tool": "catch2",
        "benches": [
          {
            "name": "ir_add",
            "value": 825.849,
            "range": "± 78.8052",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.39054,
            "range": "± 182.863",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.2639,
            "range": "± 380.459",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.36561,
            "range": "± 146.435",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.24376,
            "range": "± 159.491",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.67893,
            "range": "± 135.24",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.49753,
            "range": "± 195.549",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.12257,
            "range": "± 105.67",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.50595,
            "range": "± 118.645",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.47599,
            "range": "± 180.548",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 3.94447,
            "range": "± 450.295",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 31.5804,
            "range": "± 3.42668",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.15394,
            "range": "± 565.54",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 71.5146,
            "range": "± 4.82031",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.268,
            "range": "± 725.47",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 66.4779,
            "range": "± 4.39184",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 108.039,
            "range": "± 8.82775",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.19501,
            "range": "± 132.223",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.33425,
            "range": "± 139.815",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.07962,
            "range": "± 105.871",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.79999,
            "range": "± 158.438",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.63522,
            "range": "± 206.275",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.44708,
            "range": "± 157.073",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.61404,
            "range": "± 198.833",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.04389,
            "range": "± 99.6924",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.22394,
            "range": "± 154.158",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 2.97457,
            "range": "± 151.121",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.35582,
            "range": "± 131.847",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.7562,
            "range": "± 123.849",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.57009,
            "range": "± 178.916",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 39.4256,
            "range": "± 228.05",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.49029,
            "range": "± 141.718",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 39.125,
            "range": "± 682.825",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.4473,
            "range": "± 210.239",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.27894,
            "range": "± 194.627",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.64861,
            "range": "± 107.942",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 749.25,
            "range": "± 54.1576",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.83658,
            "range": "± 158.048",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 4.84537,
            "range": "± 389.014",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.96791,
            "range": "± 175.247",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.30744,
            "range": "± 365.024",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.88922,
            "range": "± 221.32",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.4524,
            "range": "± 208.755",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.15478,
            "range": "± 225.747",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.12697,
            "range": "± 157.268",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.76498,
            "range": "± 137.064",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.9083,
            "range": "± 3.24722",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 627.262,
            "range": "± 15.4681",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 20.7839,
            "range": "± 1.75432",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 848.893,
            "range": "± 11.7409",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.9144,
            "range": "± 2.74753",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 201.189,
            "range": "± 14.6138",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 764.289,
            "range": "± 66.9249",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 16.8888,
            "range": "± 0.887494",
            "unit": "ns",
            "extra": "100 samples\n1359 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.1134,
            "range": "± 0.388718",
            "unit": "ns",
            "extra": "100 samples\n10965 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.20657,
            "range": "± 0.296927",
            "unit": "ns",
            "extra": "100 samples\n9810 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.9347,
            "range": "± 2.14784",
            "unit": "ns",
            "extra": "100 samples\n785 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.53424,
            "range": "± 0.320609",
            "unit": "ns",
            "extra": "100 samples\n10900 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.95012,
            "range": "± 897.587",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.36402,
            "range": "± 35.9778",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 790.487,
            "range": "± 68.8819",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 6.4178,
            "range": "± 997.622",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.17111,
            "range": "± 772.468",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.28128,
            "range": "± 0.237517",
            "unit": "ns",
            "extra": "100 samples\n9784 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.01566,
            "range": "± 274.345",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 1.939,
            "range": "± 9.8683",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.50557,
            "range": "± 430.234",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 11.1103,
            "range": "± 839.429",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 8.42903,
            "range": "± 1.06942",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.08473,
            "range": "± 0.191273",
            "unit": "ns",
            "extra": "100 samples\n10942 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.90059,
            "range": "± 185.11",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.92886,
            "range": "± 9.53853",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.59378,
            "range": "± 22.9241",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.9568,
            "range": "± 867.81",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.5382,
            "range": "± 604.015",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 19.0511,
            "range": "± 1.3342",
            "unit": "ns",
            "extra": "100 samples\n1208 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 56.5962,
            "range": "± 2.74781",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 13.2844,
            "range": "± 439.447",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 97.0696,
            "range": "± 4.4265",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 176.141,
            "range": "± 5.50936",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 147.977,
            "range": "± 4.56602",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 16.9847,
            "range": "± 1.4633",
            "unit": "ns",
            "extra": "100 samples\n1377 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 43.4168,
            "range": "± 2.27453",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 7.32521,
            "range": "± 51.8658",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 74.8123,
            "range": "± 4.75403",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 157.87,
            "range": "± 4.71675",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 75.3063,
            "range": "± 3.16358",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.75387,
            "range": "± 233.128",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.46177,
            "range": "± 194.965",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 33.4519,
            "range": "± 16.5241",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 57.0223,
            "range": "± 40.4609",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 666.468,
            "range": "± 70.5066",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 695.85,
            "range": "± 83.4079",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 13.0556,
            "range": "± 601.486",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 9.87883,
            "range": "± 4.14971",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 65.2092,
            "range": "± 34.163",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.34062,
            "range": "± 94.4514",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.34325,
            "range": "± 94.0617",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 14.0095,
            "range": "± 503.091",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 15.9685,
            "range": "± 4.68742",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "2264eb6b2dddb3db413d28c57cfd2594e84c0f63",
          "message": "Cover the 0.4 pipeline in the tests and the fuzzer (#637)\n\nThe default pipeline traces straight to NIR, but several tests still looked only at the 0.3 trace and IR, and the\nfuzzer never exercised some 0.4 options.\n\nFixes:\n- mlir crashed on an internal function whose division always fails; found by the extended fuzzer.\n- The NIR region table has one entry per region() call site, not one per iteration of a statically unrolled loop.\n- The nocompiler preset builds with Clang.\n\nTests: the trace-level tests also run the direct NIR tracer, and the tests of the NIR-to-0.3-IR bridge run again.\nA test pins the concurrent loads of the GPU source tests (#636).\n\nFuzzer: programs contain internal functions, 64-bit loop counters and memory addressed by the counter; peers for the\noptional NIR passes and the remaining asmjit options; the save/load mode covers every signature shape and runs in the\nPR job and the weekly sweep; loop bodies use their index and accumulator; seeds with loops over arrays.\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQwEk2o5TYm6FJNZasx",
          "timestamp": "2026-12-23T22:00:55Z",
          "tree_id": "e8f54a57e0e43089ea4ef08937ab6bcc3ee8684f",
          "url": "https://github.com/nebulastream/nautilus/commit/2264eb6b2dddb3db413d28c57cfd2594e84c0f63"
        },
        "date": 1798063594335,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.8668,
            "range": "± 153.355",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.74486,
            "range": "± 245.743",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 35.4048,
            "range": "± 14.7184",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 18.5819,
            "range": "± 4.59451",
            "unit": "ns",
            "extra": "100 samples\n1053 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.28199,
            "range": "± 0.356996",
            "unit": "ns",
            "extra": "100 samples\n8764 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.73651,
            "range": "± 0.450576",
            "unit": "ns",
            "extra": "100 samples\n7888 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 31.3153,
            "range": "± 3.97183",
            "unit": "ns",
            "extra": "100 samples\n612 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.36574,
            "range": "± 186.193",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.49448,
            "range": "± 185.41",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.22605,
            "range": "± 161.667",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.05163,
            "range": "± 260.096",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 7.93547,
            "range": "± 307.605",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.7333,
            "range": "± 260.755",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 8.15125,
            "range": "± 248.818",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.19084,
            "range": "± 155.903",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.49769,
            "range": "± 257.95",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.20165,
            "range": "± 217.384",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.63713,
            "range": "± 201.426",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 17.5155,
            "range": "± 162.015",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.91342,
            "range": "± 227.918",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 44.7766,
            "range": "± 1.3185",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.84872,
            "range": "± 266.478",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 43.7331,
            "range": "± 509.692",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 19.3181,
            "range": "± 166.864",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 17.6777,
            "range": "± 430.619",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 18.502,
            "range": "± 490.646",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 18.8273,
            "range": "± 666.638",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 17.952,
            "range": "± 555.329",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 17.4709,
            "range": "± 600.81",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 17.7599,
            "range": "± 520.907",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 17.696,
            "range": "± 561.502",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 17.969,
            "range": "± 394.173",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 17.9319,
            "range": "± 614.095",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 18.2778,
            "range": "± 371.472",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 19.9416,
            "range": "± 578.965",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 36.6046,
            "range": "± 632.671",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 20.5188,
            "range": "± 1.17533",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 44.0105,
            "range": "± 1.24291",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 19.3868,
            "range": "± 864.899",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 36.5561,
            "range": "± 664.298",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 137.926,
            "range": "± 1.98775",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.66119,
            "range": "± 220.537",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.52545,
            "range": "± 741.074",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.01843,
            "range": "± 1.43321",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.39583,
            "range": "± 504.021",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.17433,
            "range": "± 1.18677",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.46298,
            "range": "± 340.89",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.22242,
            "range": "± 506.791",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.13342,
            "range": "± 467.044",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.55688,
            "range": "± 484.288",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.92713,
            "range": "± 560.256",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 18.9163,
            "range": "± 3.04009",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 197.132,
            "range": "± 14.1808",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 23.9964,
            "range": "± 3.3913",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 275.327,
            "range": "± 9.89892",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.3343,
            "range": "± 3.05212",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 198.331,
            "range": "± 12.0612",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 825.711,
            "range": "± 18.7055",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 14.2914,
            "range": "± 6.73733",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 17.9725,
            "range": "± 6.12889",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 25.0619,
            "range": "± 13.0955",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 18.6314,
            "range": "± 6.96377",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 24.0797,
            "range": "± 14.403",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 20.1635,
            "range": "± 6.40407",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 20.7999,
            "range": "± 7.80212",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 17.9428,
            "range": "± 7.86426",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 19.3286,
            "range": "± 7.56459",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 19.1003,
            "range": "± 6.15602",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 40.8531,
            "range": "± 14.0301",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 305.467,
            "range": "± 22.6168",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 55.6549,
            "range": "± 16.701",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 452.738,
            "range": "± 28.7251",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 40.5697,
            "range": "± 12.6502",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 287.36,
            "range": "± 20.2637",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 920.2,
            "range": "± 36.8731",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.42153,
            "range": "± 195.21",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.79497,
            "range": "± 158.286",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.83862,
            "range": "± 0.252435",
            "unit": "ns",
            "extra": "100 samples\n8865 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 6.74168,
            "range": "± 1.44356",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.49021,
            "range": "± 46.7058",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 910.842,
            "range": "± 193.027",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 7.1281,
            "range": "± 797.993",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.08983,
            "range": "± 838.448",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.81235,
            "range": "± 0.340336",
            "unit": "ns",
            "extra": "100 samples\n8151 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.25113,
            "range": "± 1.01555",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.00284,
            "range": "± 129.133",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.72462,
            "range": "± 744.965",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 13.5706,
            "range": "± 2.46381",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 9.33963,
            "range": "± 659.426",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.25284,
            "range": "± 0.107978",
            "unit": "ns",
            "extra": "100 samples\n8827 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.40404,
            "range": "± 863.928",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.10876,
            "range": "± 29.033",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.87629,
            "range": "± 248.076",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 11.9937,
            "range": "± 1.02896",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 7.23866,
            "range": "± 1.3293",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 21.1393,
            "range": "± 2.36102",
            "unit": "ns",
            "extra": "100 samples\n931 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 62.8292,
            "range": "± 6.99105",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 14.4183,
            "range": "± 333.586",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 106.225,
            "range": "± 8.29467",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 188.513,
            "range": "± 6.86869",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 163.753,
            "range": "± 10.4297",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 18.4271,
            "range": "± 1.4552",
            "unit": "ns",
            "extra": "100 samples\n1083 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 47.7163,
            "range": "± 4.99174",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 7.87303,
            "range": "± 45.18",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 86.1272,
            "range": "± 7.23851",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 170.895,
            "range": "± 8.10178",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 89.5356,
            "range": "± 5.69684",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 66.1999,
            "range": "± 21.2706",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 709.857,
            "range": "± 84.0483",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 715.965,
            "range": "± 83.3711",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 16.3105,
            "range": "± 766.191",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 11.5667,
            "range": "± 7.5001",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 85.5508,
            "range": "± 24.5682",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.54568,
            "range": "± 1.11844",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.54491,
            "range": "± 982.043",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 17.9153,
            "range": "± 1.25618",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 29.353,
            "range": "± 23.733",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 776.746,
            "range": "± 176.97",
            "unit": "ns",
            "extra": "100 samples\n26 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.96733,
            "range": "± 430.988",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.57143,
            "range": "± 1.14279",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.05376,
            "range": "± 604.411",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.65242,
            "range": "± 485.095",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.21504,
            "range": "± 287.235",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.5335,
            "range": "± 336.203",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.27406,
            "range": "± 534.891",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.21432,
            "range": "± 304.283",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.85751,
            "range": "± 353.469",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.2873,
            "range": "± 4.23405",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 693.079,
            "range": "± 20.5755",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 22.9828,
            "range": "± 5.55731",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 926.685,
            "range": "± 21.251",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 20.2745,
            "range": "± 3.78135",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 243.607,
            "range": "± 28.5358",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 883.913,
            "range": "± 118.353",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 897.923,
            "range": "± 177.389",
            "unit": "ns",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.55535,
            "range": "± 240.812",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.27152,
            "range": "± 206.352",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.57154,
            "range": "± 278.79",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.62387,
            "range": "± 317.34",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.88001,
            "range": "± 297.856",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.64335,
            "range": "± 297.907",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.16059,
            "range": "± 149.243",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.80208,
            "range": "± 419.54",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.73901,
            "range": "± 228.68",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.60568,
            "range": "± 837.287",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 36.034,
            "range": "± 4.71152",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 9.14602,
            "range": "± 1.52977",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 83.2067,
            "range": "± 7.19424",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.47789,
            "range": "± 2.776",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 75.7636,
            "range": "± 4.9099",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 115.785,
            "range": "± 13.6282",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "de64334cc99179b855f42672e32b1a3a609fdab1",
          "message": "Fold assume hints on every backend and add speculative specialization (#639)\n\nTwo extensions of the specialization plugin (docs/specialization.md).\n\nAssume hints: the nautilus_assume_* hints only did something on mlir. The required pass specialization.assume turns\nthem into facts on the SSA NIR for tbc, cpp and asmjit, folds what those decide and removes the calls\n(specialization.foldAssumptions). It is a pass and not part of the tracer because a path without the hint can merge\ninto code recorded behind it.\n\nSpeculation: SpecializedFunction and SpecializedModule compile code to record its profiles, again for what they saw,\nguarded, and again if the guards fail too often. The code behind a failed guard is a generic version of the rest of the\nscope in the same function, so no frame has to be rebuilt. Compilations run in the background, a failed one never\nreaches a call, status() tells what a version relies on, and the specialization.* options win over the code.\n\nFix: nautilus_assume_aligned passed the alignment through val<int8_t>, so 128 became -128 and 256 became 0.\n\nTests: the limits of types and options, throwing divisions, functions destroyed or called while they compile, and\nrandom programs against an oracle, for the pass and for traced code in every version. CI runs the speculation demo.\nThe golden NIR images change with the new code-affecting option.\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQxMA2PXatLmBGLyAtp",
          "timestamp": "2026-12-23T23:48:29Z",
          "tree_id": "c6930c611234aa98806223263ee53b8271849c96",
          "url": "https://github.com/nebulastream/nautilus/commit/de64334cc99179b855f42672e32b1a3a609fdab1"
        },
        "date": 1798069994082,
        "tool": "catch2",
        "benches": [
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.16766,
            "range": "± 150.247",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.63133,
            "range": "± 119.321",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.61733,
            "range": "± 202.458",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.43146,
            "range": "± 183.09",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 31.7374,
            "range": "± 3.05906",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 17.1801,
            "range": "± 1.40426",
            "unit": "ns",
            "extra": "100 samples\n1348 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.07931,
            "range": "± 0.21534",
            "unit": "ns",
            "extra": "100 samples\n10830 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.16572,
            "range": "± 0.270694",
            "unit": "ns",
            "extra": "100 samples\n9690 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.4643,
            "range": "± 1.55259",
            "unit": "ns",
            "extra": "100 samples\n777 iterations"
          },
          {
            "name": "ir_add",
            "value": 835.642,
            "range": "± 54.8991",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.48777,
            "range": "± 159.663",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.15183,
            "range": "± 212.354",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.49812,
            "range": "± 191.531",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.51608,
            "range": "± 223.97",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.86612,
            "range": "± 163.667",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.59539,
            "range": "± 141.379",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.13618,
            "range": "± 89.6336",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.67827,
            "range": "± 156.952",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.6644,
            "range": "± 165.928",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.13493,
            "range": "± 421.043",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 32.0408,
            "range": "± 3.56203",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.47834,
            "range": "± 583.244",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 74.816,
            "range": "± 4.13639",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.61773,
            "range": "± 867.387",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 70.0707,
            "range": "± 5.80856",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 109.168,
            "range": "± 14.4091",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.62241,
            "range": "± 0.505446",
            "unit": "ns",
            "extra": "100 samples\n10882 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.98355,
            "range": "± 1.05845",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.3718,
            "range": "± 40.5231",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 822.574,
            "range": "± 152.857",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 6.36949,
            "range": "± 923.788",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.31519,
            "range": "± 902.155",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.36649,
            "range": "± 0.160207",
            "unit": "ns",
            "extra": "100 samples\n9951 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.05251,
            "range": "± 321.307",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 1.94299,
            "range": "± 12.6346",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.5085,
            "range": "± 534.043",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 11.4507,
            "range": "± 1.17938",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 8.41251,
            "range": "± 756.751",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.08252,
            "range": "± 0.173136",
            "unit": "ns",
            "extra": "100 samples\n10915 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.92435,
            "range": "± 280.444",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.9348,
            "range": "± 15.626",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.64719,
            "range": "± 174.221",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.9375,
            "range": "± 827.886",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.44068,
            "range": "± 381.764",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 19.1668,
            "range": "± 1.76365",
            "unit": "ns",
            "extra": "100 samples\n1173 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 56.8372,
            "range": "± 2.65324",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 13.2445,
            "range": "± 30.9738",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 94.7273,
            "range": "± 3.7583",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 173.215,
            "range": "± 3.79901",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 147.629,
            "range": "± 3.97147",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 16.8515,
            "range": "± 1.02907",
            "unit": "ns",
            "extra": "100 samples\n1357 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 43.3498,
            "range": "± 2.08984",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 7.31887,
            "range": "± 75.3909",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 73.3448,
            "range": "± 4.66916",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 156.372,
            "range": "± 4.36712",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 74.1472,
            "range": "± 4.01006",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 54.5175,
            "range": "± 23.6366",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 685.672,
            "range": "± 64.0697",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 685.398,
            "range": "± 35.5895",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 12.9856,
            "range": "± 587.878",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 9.79709,
            "range": "± 3.68545",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 64.6493,
            "range": "± 33.244",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.36416,
            "range": "± 49.7904",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.38466,
            "range": "± 98.7138",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 14.0015,
            "range": "± 832.266",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 16.3376,
            "range": "± 7.82949",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 741.847,
            "range": "± 60.9297",
            "unit": "ns",
            "extra": "100 samples\n32 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.77678,
            "range": "± 140.174",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 4.79767,
            "range": "± 319.693",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.96182,
            "range": "± 123.848",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.20112,
            "range": "± 259.483",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.0053,
            "range": "± 170.932",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.355,
            "range": "± 179.523",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 2.87276,
            "range": "± 168.922",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.16384,
            "range": "± 216.573",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.68451,
            "range": "± 150.9",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.6253,
            "range": "± 1.40939",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 615.974,
            "range": "± 10.6738",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 20.7228,
            "range": "± 1.72322",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 845.231,
            "range": "± 15.6368",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.5826,
            "range": "± 3.058",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 206.881,
            "range": "± 14.3877",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 814.688,
            "range": "± 66.1712",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.33867,
            "range": "± 699.23",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.46695,
            "range": "± 716.508",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.14138,
            "range": "± 108.165",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.87802,
            "range": "± 151.561",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.83711,
            "range": "± 863.628",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.53418,
            "range": "± 171.586",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.77479,
            "range": "± 371.908",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.10783,
            "range": "± 96.3909",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.3074,
            "range": "± 154.211",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.06181,
            "range": "± 144.223",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.44227,
            "range": "± 133.746",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.9074,
            "range": "± 830.404",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.65457,
            "range": "± 99.0069",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 39.9357,
            "range": "± 1.07382",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.50888,
            "range": "± 104.154",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 39.0552,
            "range": "± 966.128",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.5897,
            "range": "± 402.089",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 12.8941,
            "range": "± 695.748",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.1771,
            "range": "± 629.993",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.5572,
            "range": "± 591.92",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 13.1137,
            "range": "± 679.084",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.3165,
            "range": "± 198.598",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.2286,
            "range": "± 304.246",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.3058,
            "range": "± 539.52",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.2124,
            "range": "± 967.009",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.1134,
            "range": "± 342.73",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.0513,
            "range": "± 342.472",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.4439,
            "range": "± 250.18",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 28.0613,
            "range": "± 473.886",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 15.0927,
            "range": "± 1.12454",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 34.2701,
            "range": "± 940.284",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.4026,
            "range": "± 287.817",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 28.2145,
            "range": "± 464.195",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 117.802,
            "range": "± 1.65431",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.7101,
            "range": "± 128.74",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.59779,
            "range": "± 297.732",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.32817,
            "range": "± 614.658",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.55335,
            "range": "± 329.166",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.53263,
            "range": "± 692.91",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.77025,
            "range": "± 256.555",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.54589,
            "range": "± 380.729",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.87149,
            "range": "± 428.928",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.92116,
            "range": "± 294.453",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.09179,
            "range": "± 236.934",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 19.382,
            "range": "± 1.90671",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 196.145,
            "range": "± 6.04366",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 24.6828,
            "range": "± 1.55034",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 277.609,
            "range": "± 6.9827",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.7319,
            "range": "± 1.67047",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 196.831,
            "range": "± 6.63196",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 910.389,
            "range": "± 11.5762",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.30846,
            "range": "± 2.09103",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 12.2921,
            "range": "± 3.92936",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 18.4202,
            "range": "± 3.96563",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 12.7328,
            "range": "± 3.44097",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 17.3968,
            "range": "± 3.11466",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 14.0267,
            "range": "± 2.31093",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 14.565,
            "range": "± 2.89811",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 12.6619,
            "range": "± 4.23561",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 13.5491,
            "range": "± 2.95554",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 13.3845,
            "range": "± 3.2716",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 33.0216,
            "range": "± 7.30406",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 276.329,
            "range": "± 13.5051",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 46.7773,
            "range": "± 7.68",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 410.484,
            "range": "± 12.6435",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 32.87,
            "range": "± 4.84473",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 260.052,
            "range": "± 13.2617",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 850.904,
            "range": "± 14.3088",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "5d8ecd3586255010e2544d8349d00cd5803b0a07",
          "message": "Speed up the code of the asmjit backend and its register allocation (#642)\n\nBetter machine code from the asmjit backend on x86-64 and AArch64, at fewer instructions per compile.\n\nx86-64: two compares of one value with constants become one range check, && and || feed the branch without a bool in\nbetween, a load, an operation and a store to the same address become one instruction, and a loop condition of two parts\nexits with a jump each. AArch64: chains of compares use ccmp and fccmp. Both: a select of 1 and 0 is its condition, and\n8- and 16-bit arithmetic does not extend values whose upper bits nobody reads.\n\nRegister allocation (vendored AsmJit): values of inner loops get registers first, more copies are avoided, and the\nallocator does less work.\n\nConversion to SSA, for every backend: a branch whose sides only set a bool to true and false is its condition, which is\nwhat comparing two references traces to.\n\nFix: the NIR tracer assigned a pointer constant that a second path reaches before its declaration (NIR-V050). The\ndeclaration moves to the entry block, as that of other constants did.\n\nTests: selection.nir, conversion tests, mode tests with counters, and new kernels for the asm-diff corpus.\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQygrxquKZ4aMTrzEtQ",
          "timestamp": "2026-12-24T08:09:27Z",
          "tree_id": "a5db0030c44cc9f4bec9334926910c2374fbbde2",
          "url": "https://github.com/nebulastream/nautilus/commit/5d8ecd3586255010e2544d8349d00cd5803b0a07"
        },
        "date": 1798100189820,
        "tool": "catch2",
        "benches": [
          {
            "name": "ir_add",
            "value": 1270.14,
            "range": "± 80789.1",
            "unit": "ns",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.20537,
            "range": "± 287.835",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.12674,
            "range": "± 250.204",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.14182,
            "range": "± 154.463",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.46949,
            "range": "± 265.431",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.72644,
            "range": "± 244.8",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.31528,
            "range": "± 268.413",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.74316,
            "range": "± 172.862",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.31377,
            "range": "± 186.283",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.25428,
            "range": "± 253.006",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.70825,
            "range": "± 440.168",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 49.1313,
            "range": "± 4.57332",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.8039,
            "range": "± 807.518",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 107.56,
            "range": "± 5.0421",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.58461,
            "range": "± 1.06205",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 100.536,
            "range": "± 6.91932",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 154.249,
            "range": "± 15.6371",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.07917,
            "range": "± 0.313917",
            "unit": "ns",
            "extra": "100 samples\n8440 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.59545,
            "range": "± 425.302",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.9159,
            "range": "± 51.1131",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 934.031,
            "range": "± 91.3975",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 18.8058,
            "range": "± 1.78844",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.50656,
            "range": "± 1.07535",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.30458,
            "range": "± 0.736919",
            "unit": "ns",
            "extra": "100 samples\n7657 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.34067,
            "range": "± 1.23357",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.7662,
            "range": "± 159.383",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 23.4681,
            "range": "± 2.36326",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 27.194,
            "range": "± 3.51105",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 19.0703,
            "range": "± 2.8829",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.64245,
            "range": "± 0.525581",
            "unit": "ns",
            "extra": "100 samples\n7919 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 5.10048,
            "range": "± 1.09349",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.75617,
            "range": "± 74.911",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 6.39566,
            "range": "± 851.497",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 25.5483,
            "range": "± 2.83123",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 11.9597,
            "range": "± 2.05086",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 29.9256,
            "range": "± 5.46889",
            "unit": "ns",
            "extra": "100 samples\n1096 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 102.986,
            "range": "± 8.09649",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 20.1749,
            "range": "± 956.075",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 147.861,
            "range": "± 16.0831",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 250.823,
            "range": "± 16.3055",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 216.873,
            "range": "± 15.9412",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 28.0076,
            "range": "± 6.66053",
            "unit": "ns",
            "extra": "100 samples\n1186 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 35.8284,
            "range": "± 5.73468",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 7.13628,
            "range": "± 165.187",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 125.984,
            "range": "± 33.4067",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 252.911,
            "range": "± 49.3182",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 108.722,
            "range": "± 15.3362",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.39136,
            "range": "± 124.947",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.57199,
            "range": "± 115.618",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.26402,
            "range": "± 96.7864",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.1769,
            "range": "± 138.143",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 9.37758,
            "range": "± 5.15706",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.6262,
            "range": "± 4.85967",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 9.42676,
            "range": "± 4.72905",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.22351,
            "range": "± 110.211",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.77301,
            "range": "± 167.84",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.5063,
            "range": "± 148.987",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.15346,
            "range": "± 168.024",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 22.8169,
            "range": "± 4.92373",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.10804,
            "range": "± 142.633",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 17.751,
            "range": "± 6.60442",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.87911,
            "range": "± 4.84051",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 16.5449,
            "range": "± 4.83178",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 28.4153,
            "range": "± 7.61424",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 22.9005,
            "range": "± 6.09298",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 23.1904,
            "range": "± 6.46562",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 23.1086,
            "range": "± 5.61527",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 23.2002,
            "range": "± 4.99366",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 23.9293,
            "range": "± 5.7935",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 23.884,
            "range": "± 6.21287",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 23.8242,
            "range": "± 6.57764",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 23.754,
            "range": "± 7.21091",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 24.0134,
            "range": "± 5.81926",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 23.1983,
            "range": "± 5.68778",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 24.2642,
            "range": "± 4.6789",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 46.2986,
            "range": "± 8.92757",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 25.8754,
            "range": "± 7.19928",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 55.2553,
            "range": "± 8.14354",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 25.7512,
            "range": "± 5.63755",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 47.1033,
            "range": "± 7.29866",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 176.513,
            "range": "± 7.54116",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.37522,
            "range": "± 396.174",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.73927,
            "range": "± 607.78",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.25558,
            "range": "± 773.68",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.50362,
            "range": "± 460.315",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.58549,
            "range": "± 668.239",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.70083,
            "range": "± 483.198",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.46829,
            "range": "± 621.894",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.14411,
            "range": "± 549.016",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.73963,
            "range": "± 474.392",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.75906,
            "range": "± 297.777",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 22.5814,
            "range": "± 2.63387",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 238.895,
            "range": "± 10.8219",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 29.1172,
            "range": "± 4.73972",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 326.808,
            "range": "± 11.5141",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 23.0787,
            "range": "± 3.53465",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 240.969,
            "range": "± 13.1566",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 938.605,
            "range": "± 17.693",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 24.1784,
            "range": "± 5.33819",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 39.649,
            "range": "± 9.05791",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 49.2072,
            "range": "± 12.3021",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 40.4825,
            "range": "± 10.0992",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 49.3044,
            "range": "± 9.44078",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 45.0532,
            "range": "± 8.94036",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 43.6265,
            "range": "± 8.632",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 30.7204,
            "range": "± 5.6406",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 41.4915,
            "range": "± 9.12209",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 230.295,
            "range": "± 1.85953",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 66.7827,
            "range": "± 10.7913",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 382.066,
            "range": "± 12.2937",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 86.3979,
            "range": "± 9.53273",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 573.573,
            "range": "± 16.5649",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 69.8872,
            "range": "± 10.2478",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 371.953,
            "range": "± 36.6055",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1163.9299999999998,
            "range": "± 20048.7",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 26.988,
            "range": "± 5.99229",
            "unit": "ns",
            "extra": "100 samples\n1220 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.47746,
            "range": "± 0.360917",
            "unit": "ns",
            "extra": "100 samples\n8460 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 4.07703,
            "range": "± 0.896866",
            "unit": "ns",
            "extra": "100 samples\n7298 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 43.5218,
            "range": "± 7.2062",
            "unit": "ns",
            "extra": "100 samples\n705 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1248.17,
            "range": "± 247206",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.66997,
            "range": "± 382.577",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 7.20505,
            "range": "± 1.20059",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.69947,
            "range": "± 403.317",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.77649,
            "range": "± 745.036",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.87858,
            "range": "± 509.635",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.48783,
            "range": "± 565.705",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.58898,
            "range": "± 683.259",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 3.11768,
            "range": "± 479.378",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.58179,
            "range": "± 321.795",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 25.7234,
            "range": "± 6.09454",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 992.42,
            "range": "± 45.7962",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 29.3747,
            "range": "± 4.47426",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1325.15,
            "range": "± 51815.2",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 25.1792,
            "range": "± 4.19944",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 284.478,
            "range": "± 20.2315",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1072.3400000000001,
            "range": "± 128880",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 82.7308,
            "range": "± 20.755",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 672.632,
            "range": "± 61.0894",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 675.161,
            "range": "± 63.2988",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 22.4225,
            "range": "± 5.71397",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 24.2761,
            "range": "± 6.37159",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 151.87,
            "range": "± 111.828",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.48544,
            "range": "± 106.777",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.46688,
            "range": "± 85.2267",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 23.7596,
            "range": "± 6.51278",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 61.0852,
            "range": "± 10.0957",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.22722,
            "range": "± 480.046",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.90878,
            "range": "± 289.146",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 57.4357,
            "range": "± 4.35461",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.92661,
            "range": "± 151.899",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.7106,
            "range": "± 122.583",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "b90a90fc0e0368213eb8e9e13afe95d80709e498",
          "message": "[PR 13, 16, 18, 19] Native payloads and caches, extension types, playground server, GPU validation, release preparation (#640)\n\nRows PR 13, 14, 16 and 18 of the 0.4 plan, and the preparation of the release (row 19).\n\n- Artifacts with the native code of the mlir backend (M5.6), the cache plugin with its levels L0, L1 and L2 (M5.7), and\n  compatibility fixtures of 0.4.0 (M5.9).\n- Extension types and operations on every backend. val<vec<T>> and val<__int128> are values of the IR instead of\n  addresses in slot rings (M6.5-M6.7).\n- The MCP server of the playground (M5.10).\n- GPU: cached device modules, launch timing, a fuzzer on the emulator and a validation tool for hardware (M7.6, M7.7).\n  CI runs the suite on the Metal device of the macOS runner. The performance targets on Metal are not measured, and\n  nothing has run on NVIDIA hardware. D19 and D20 are decided as proposed.\n- Version 0.4.0, changelog, migration guide, installed package and validation record (M8). The release itself is open.\n- asmjit: objects on the stack that need more than 16 bytes of alignment on AArch64, or 64 on x86-64, get it.\n\nFrom main: make val<bool>::operator bool explicit (#626), a lint plugin (#625), widen a 32-bit unsigned offset before\nnegating it in ptr - n (#627), narrow stack arguments on Apple arm64 (#629), and deterministic output of the inlining\npass (#635). nautilus-0.4 now has every commit of main up to a717fa95.\n\nCo-Authored-By: Lukas Schwerdtfeger <lukas.schwerdtfeger@gmail.com>\nCo-Authored-By: Chaitanya Deshpande <111008956+chaitanya0305@users.noreply.github.com>\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQxrDW8GNLuLVx2QxtF",
          "timestamp": "2026-12-24T08:48:06Z",
          "tree_id": "a5eca15b977482c7e3e7878fd1f8735ddf60f8cd",
          "url": "https://github.com/nebulastream/nautilus/commit/b90a90fc0e0368213eb8e9e13afe95d80709e498"
        },
        "date": 1798103366093,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.01,
            "range": "± 102.58",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.73505,
            "range": "± 93.9662",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 57.3649,
            "range": "± 7.78862",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.06247,
            "range": "± 0.201359",
            "unit": "ns",
            "extra": "100 samples\n8463 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.55528,
            "range": "± 137.988",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.91371,
            "range": "± 26.5778",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 947.391,
            "range": "± 109.42",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 18.9758,
            "range": "± 2.15266",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.64089,
            "range": "± 1.16607",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.20053,
            "range": "± 0.746246",
            "unit": "ns",
            "extra": "100 samples\n7663 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.30083,
            "range": "± 877.732",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.73388,
            "range": "± 59.8625",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 23.9822,
            "range": "± 3.82192",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 26.2655,
            "range": "± 2.62129",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 19.0247,
            "range": "± 3.07147",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.52167,
            "range": "± 0.199075",
            "unit": "ns",
            "extra": "100 samples\n8392 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 5.01794,
            "range": "± 1.00034",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.63392,
            "range": "± 59.498",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 6.48927,
            "range": "± 999.487",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 25.596,
            "range": "± 2.8291",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 11.877,
            "range": "± 2.32784",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 28.88,
            "range": "± 5.65488",
            "unit": "ns",
            "extra": "100 samples\n1097 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 100.215,
            "range": "± 7.68921",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 19.9686,
            "range": "± 118.893",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 148.274,
            "range": "± 11.7043",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 264.556,
            "range": "± 9.13551",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 273.469,
            "range": "± 52.5659",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 27.5863,
            "range": "± 6.02039",
            "unit": "ns",
            "extra": "100 samples\n1146 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 34.4985,
            "range": "± 3.85393",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 7.14383,
            "range": "± 149.126",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 117.266,
            "range": "± 18.6102",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 248.571,
            "range": "± 12.5486",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 108.582,
            "range": "± 13.1",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 79.4497,
            "range": "± 20.4707",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 676.414,
            "range": "± 61.0549",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 672.688,
            "range": "± 58.6873",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 22.4178,
            "range": "± 5.91534",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 24.3168,
            "range": "± 7.35605",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 138.962,
            "range": "± 80.1649",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.4663,
            "range": "± 82.8808",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.47739,
            "range": "± 93.43",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 23.693,
            "range": "± 5.39406",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 193.597,
            "range": "± 1.31939",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.38551,
            "range": "± 124.855",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.57253,
            "range": "± 127.388",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.28167,
            "range": "± 114.888",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.16263,
            "range": "± 158.701",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 9.29535,
            "range": "± 4.83724",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.63042,
            "range": "± 5.20847",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 8.97757,
            "range": "± 2.21655",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.23858,
            "range": "± 112.088",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.78251,
            "range": "± 215.342",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.46847,
            "range": "± 152.568",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.12006,
            "range": "± 155.068",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 22.3839,
            "range": "± 5.79528",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.09904,
            "range": "± 156.865",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 17.0879,
            "range": "± 6.69836",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.50503,
            "range": "± 5.10526",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 15.6077,
            "range": "± 4.96367",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 27.1708,
            "range": "± 5.41471",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 21.9512,
            "range": "± 5.1531",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 22.4868,
            "range": "± 5.13015",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 23.0843,
            "range": "± 5.92606",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 22.9039,
            "range": "± 6.37194",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 22.8898,
            "range": "± 5.83035",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 23.0896,
            "range": "± 5.93732",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 23.0484,
            "range": "± 6.27487",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 22.4799,
            "range": "± 5.53507",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 22.8181,
            "range": "± 6.62942",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 22.6788,
            "range": "± 6.75515",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 23.8997,
            "range": "± 5.28867",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 44.8458,
            "range": "± 3.90008",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 25.3585,
            "range": "± 6.50556",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 54.7293,
            "range": "± 6.3799",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 24.6276,
            "range": "± 7.06662",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 45.5055,
            "range": "± 5.53558",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 176.078,
            "range": "± 7.29724",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.31995,
            "range": "± 188.002",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.93274,
            "range": "± 1.45791",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 9.09381,
            "range": "± 1.51962",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.73666,
            "range": "± 446.591",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 7.17405,
            "range": "± 730.491",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.80123,
            "range": "± 350.333",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.87538,
            "range": "± 524.019",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.71715,
            "range": "± 604.354",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.94285,
            "range": "± 427.504",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.99119,
            "range": "± 469.828",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 24.4694,
            "range": "± 2.96129",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 247.803,
            "range": "± 8.1858",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 30.4135,
            "range": "± 2.8131",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 341.453,
            "range": "± 9.22788",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 24.0288,
            "range": "± 2.2282",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 249.719,
            "range": "± 8.34691",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1117.27,
            "range": "± 18437.3",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 23.5037,
            "range": "± 4.16406",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 33.5738,
            "range": "± 5.31389",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 46.6883,
            "range": "± 9.39811",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 38.5557,
            "range": "± 8.82064",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 48.0167,
            "range": "± 8.86885",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 44.8396,
            "range": "± 9.14093",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 430.601,
            "range": "± 3.85578",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 30.1099,
            "range": "± 6.82397",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 40.5937,
            "range": "± 8.93297",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 516.526,
            "range": "± 4.74007",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 67.4186,
            "range": "± 9.71309",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 390.066,
            "range": "± 15.102",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 88.2739,
            "range": "± 13.9724",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 1084.59,
            "range": "± 4970.900000000001",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 70.1881,
            "range": "± 11.6401",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 368.761,
            "range": "± 21.6644",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1198.49,
            "range": "± 59038.5",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1274.21,
            "range": "± 81956.8",
            "unit": "ns",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.1867,
            "range": "± 181.662",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.08001,
            "range": "± 252.983",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.14265,
            "range": "± 186.228",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.41556,
            "range": "± 313.998",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.75197,
            "range": "± 235.675",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.30865,
            "range": "± 221.087",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.75547,
            "range": "± 167.765",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.30786,
            "range": "± 179.787",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.262,
            "range": "± 179.963",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.83213,
            "range": "± 692.368",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 52.0335,
            "range": "± 4.49613",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 11.1398,
            "range": "± 1.37003",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 114.967,
            "range": "± 6.91691",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 10.0204,
            "range": "± 1.07889",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 104.928,
            "range": "± 7.70555",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 137.101,
            "range": "± 17.5165",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1126.5700000000002,
            "range": "± 127250",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.61813,
            "range": "± 299.039",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 7.06498,
            "range": "± 997.937",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.56695,
            "range": "± 290.245",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.60529,
            "range": "± 558.865",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.76905,
            "range": "± 341.747",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.55421,
            "range": "± 497.225",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.57059,
            "range": "± 509.893",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 3.06874,
            "range": "± 353.678",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.38307,
            "range": "± 265.604",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 27.3945,
            "range": "± 6.56989",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 985.121,
            "range": "± 32.3843",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 30.5482,
            "range": "± 5.29558",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1301.8700000000001,
            "range": "± 31873.7",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 25.238,
            "range": "± 3.07991",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 286.703,
            "range": "± 23.2933",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1119.55,
            "range": "± 119132",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 26.1067,
            "range": "± 4.88354",
            "unit": "ns",
            "extra": "100 samples\n1185 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.46097,
            "range": "± 0.296781",
            "unit": "ns",
            "extra": "100 samples\n8472 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 4.28307,
            "range": "± 2.22189",
            "unit": "ns",
            "extra": "100 samples\n7355 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 41.3724,
            "range": "± 2.97269",
            "unit": "ns",
            "extra": "100 samples\n722 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.91141,
            "range": "± 141.646",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 2.2317,
            "range": "± 5.19057",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "8e44790bce9e21fdebe6f26a39f4dade97d6c996",
          "message": "Speed up the tbc interpreter and its copy-and-patch JIT (#643)",
          "timestamp": "2026-12-24T12:54:20+01:00",
          "tree_id": "1af1d14596691e4aa327eb30c63ab23450f78e77",
          "url": "https://github.com/nebulastream/nautilus/commit/8e44790bce9e21fdebe6f26a39f4dade97d6c996"
        },
        "date": 1798114719298,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.05948,
            "range": "± 92.4386",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.84663,
            "range": "± 320.038",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 50.4385,
            "range": "± 3.21967",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1097.5,
            "range": "± 96637.90000000001",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.53494,
            "range": "± 223.925",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.86431,
            "range": "± 1.11059",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.53552,
            "range": "± 144.219",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.36885,
            "range": "± 394.154",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.54029,
            "range": "± 185.251",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.24442,
            "range": "± 294.799",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.24472,
            "range": "± 356.466",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.96408,
            "range": "± 255.225",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.36798,
            "range": "± 172.759",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 23.8426,
            "range": "± 1.78993",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 966.84,
            "range": "± 28.8437",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 38.5566,
            "range": "± 9.92058",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1256.53,
            "range": "± 19349",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 24.5438,
            "range": "± 2.15845",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 266.431,
            "range": "± 13.0598",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1028.2199999999998,
            "range": "± 104152",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.13444,
            "range": "± 0.486404",
            "unit": "ns",
            "extra": "100 samples\n8452 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.63778,
            "range": "± 414.441",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.91935,
            "range": "± 28.9419",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 939.001,
            "range": "± 93.6578",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 19.7222,
            "range": "± 8.97805",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.5616,
            "range": "± 1.12173",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.206,
            "range": "± 0.792406",
            "unit": "ns",
            "extra": "100 samples\n7657 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.13842,
            "range": "± 1.07754",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.67068,
            "range": "± 57.8787",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 23.127,
            "range": "± 2.51038",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 25.8966,
            "range": "± 1.93639",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 18.5094,
            "range": "± 2.00142",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.51569,
            "range": "± 0.360234",
            "unit": "ns",
            "extra": "100 samples\n8452 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.87145,
            "range": "± 572.283",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.61154,
            "range": "± 16.5187",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 6.3391,
            "range": "± 463.532",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 25.3223,
            "range": "± 1.80688",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 11.6308,
            "range": "± 1.61781",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 23.247,
            "range": "± 2.37411",
            "unit": "ns",
            "extra": "100 samples\n1311 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 81.2397,
            "range": "± 5.92774",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 10.1653,
            "range": "± 72.8626",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 34.5457,
            "range": "± 4.05291",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 42.4353,
            "range": "± 4.35669",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 111.341,
            "range": "± 7.07983",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 24.6148,
            "range": "± 1.98334",
            "unit": "ns",
            "extra": "100 samples\n1189 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 4.88006,
            "range": "± 791.628",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.62992,
            "range": "± 26.2973",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 6.52167,
            "range": "± 862.314",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 25.9347,
            "range": "± 3.02323",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 12.0548,
            "range": "± 1.97034",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.83,
            "range": "± 5.19601",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 3.0168,
            "range": "± 5.23447",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.21395,
            "range": "± 59.5747",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.56164,
            "range": "± 5.13127",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.65938,
            "range": "± 5.08839",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.91472,
            "range": "± 103.903",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.32683,
            "range": "± 96.1729",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.15651,
            "range": "± 20.827",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.60337,
            "range": "± 66.0585",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.31918,
            "range": "± 74.5644",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.97954,
            "range": "± 73.1407",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 21.7394,
            "range": "± 5.45483",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.22939,
            "range": "± 109.512",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 17.174,
            "range": "± 5.00485",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.11391,
            "range": "± 34.7634",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 16.6115,
            "range": "± 6.58615",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 27.0724,
            "range": "± 7.71359",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 21.1269,
            "range": "± 4.83226",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 21.5929,
            "range": "± 5.19544",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 22.21,
            "range": "± 6.42147",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 21.6853,
            "range": "± 5.80315",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 21.9123,
            "range": "± 5.27111",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 21.7938,
            "range": "± 6.05001",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 21.6913,
            "range": "± 6.03741",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 21.6732,
            "range": "± 6.65201",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 21.5745,
            "range": "± 5.4812",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 21.4574,
            "range": "± 6.45246",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 23.2894,
            "range": "± 5.91787",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 44.1856,
            "range": "± 7.52842",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 24.2238,
            "range": "± 6.02634",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 53.9328,
            "range": "± 8.91008",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 23.273,
            "range": "± 5.29921",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 43.958,
            "range": "± 5.79501",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 175.368,
            "range": "± 7.57368",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.2232,
            "range": "± 180.454",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.57788,
            "range": "± 375.639",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.3575,
            "range": "± 730.985",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.50878,
            "range": "± 367.99",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.69683,
            "range": "± 654.61",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.61908,
            "range": "± 273.049",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.50681,
            "range": "± 426.84",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.1126,
            "range": "± 289.754",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.82797,
            "range": "± 401.911",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.92457,
            "range": "± 635.165",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 22.0026,
            "range": "± 1.49363",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 241.621,
            "range": "± 10.7531",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 28.5732,
            "range": "± 2.07209",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 330.813,
            "range": "± 11.7966",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 22.4964,
            "range": "± 1.8803",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 247.976,
            "range": "± 16.5095",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1064.52,
            "range": "± 17681.2",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 23.3533,
            "range": "± 2.61758",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 38.7629,
            "range": "± 5.77336",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 136.185,
            "range": "± 878.142",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 38.6271,
            "range": "± 4.14801",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 47.8315,
            "range": "± 5.57112",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 44.368,
            "range": "± 4.23972",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 43.5877,
            "range": "± 5.44068",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 31.8704,
            "range": "± 3.99335",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 325.778,
            "range": "± 2.78963",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 40.8025,
            "range": "± 4.95818",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 65.506,
            "range": "± 6.53196",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 380.267,
            "range": "± 11.0437",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 612.68,
            "range": "± 5.15167",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 574.997,
            "range": "± 30.2989",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 67.6879,
            "range": "± 6.56919",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 363.364,
            "range": "± 10.8188",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1156.55,
            "range": "± 12451",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.89625,
            "range": "± 106.451",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 2.1865,
            "range": "± 5.17257",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1321.6699999999998,
            "range": "± 56229.100000000006",
            "unit": "ns",
            "extra": "100 samples\n22 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.12849,
            "range": "± 119.895",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.37386,
            "range": "± 562.629",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.20223,
            "range": "± 384.572",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.46989,
            "range": "± 215.722",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.68966,
            "range": "± 157.377",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.30679,
            "range": "± 178.399",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.81519,
            "range": "± 108.107",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.30814,
            "range": "± 142.567",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.23097,
            "range": "± 127.063",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.6384,
            "range": "± 377.669",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 53.1217,
            "range": "± 4.08347",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.6604,
            "range": "± 894.374",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 116.761,
            "range": "± 7.39631",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.67237,
            "range": "± 971.753",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 106.347,
            "range": "± 6.62516",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 133.233,
            "range": "± 6.00946",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 21.7236,
            "range": "± 1.74347",
            "unit": "ns",
            "extra": "100 samples\n1338 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.4719,
            "range": "± 0.332764",
            "unit": "ns",
            "extra": "100 samples\n8443 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 4.05222,
            "range": "± 0.798814",
            "unit": "ns",
            "extra": "100 samples\n7732 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 41.3506,
            "range": "± 4.11483",
            "unit": "ns",
            "extra": "100 samples\n736 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 143.166,
            "range": "± 266.521",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 655.958,
            "range": "± 15.9761",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 661.612,
            "range": "± 16.3069",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 21.4681,
            "range": "± 6.12003",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 23.7963,
            "range": "± 4.17702",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 146.549,
            "range": "± 106.19",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.43922,
            "range": "± 21.4596",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.44405,
            "range": "± 24.2797",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 23.0053,
            "range": "± 7.16799",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 582.802,
            "range": "± 5.1706",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "047ab4a9e020f55fc9979ff4c9446c9630a8e8c2",
          "message": "Add a Rust API on the C API (#644)",
          "timestamp": "2026-12-24T13:40:52+01:00",
          "tree_id": "b8f04740907d193534c2b29402c20beb891323f1",
          "url": "https://github.com/nebulastream/nautilus/commit/047ab4a9e020f55fc9979ff4c9446c9630a8e8c2"
        },
        "date": 1798116531276,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.61166,
            "range": "± 70.8556",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.37472,
            "range": "± 99.1068",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 31.8212,
            "range": "± 3.32671",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 688.358,
            "range": "± 54.1742",
            "unit": "ns",
            "extra": "100 samples\n33 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.75469,
            "range": "± 128.857",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 4.83039,
            "range": "± 607.279",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.84963,
            "range": "± 131.536",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.31849,
            "range": "± 401.697",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.79023,
            "range": "± 252.841",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.24114,
            "range": "± 340.385",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 2.91886,
            "range": "± 264.937",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.0842,
            "range": "± 162.137",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.66443,
            "range": "± 184.327",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.3117,
            "range": "± 1.08187",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 581.809,
            "range": "± 11.0187",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 20.1533,
            "range": "± 1.84446",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 809.099,
            "range": "± 17.7085",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 17.7713,
            "range": "± 2.56102",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 183.032,
            "range": "± 13.3768",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 737.359,
            "range": "± 75.6317",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 785.393,
            "range": "± 86.2686",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.36444,
            "range": "± 105.932",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.04516,
            "range": "± 141.015",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.3137,
            "range": "± 125.992",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.2588,
            "range": "± 227.884",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.65343,
            "range": "± 177.256",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.45297,
            "range": "± 110.76",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.12588,
            "range": "± 84.295",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.45268,
            "range": "± 142.719",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.43336,
            "range": "± 110.388",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.00807,
            "range": "± 513.867",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 30.9421,
            "range": "± 2.66079",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.24989,
            "range": "± 744.158",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 71.113,
            "range": "± 6.81869",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.02897,
            "range": "± 560.404",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 64.2899,
            "range": "± 4.07304",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 107.528,
            "range": "± 9.09558",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 57.4924,
            "range": "± 35.8951",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 667.507,
            "range": "± 68.9242",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 697.798,
            "range": "± 78.6772",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.53235,
            "range": "± 0.168658",
            "unit": "ns",
            "extra": "100 samples\n10807 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.83079,
            "range": "± 593.689",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.37244,
            "range": "± 37.2909",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 780.847,
            "range": "± 56.3816",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 6.3024,
            "range": "± 717.339",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.20949,
            "range": "± 676.368",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.44516,
            "range": "± 0.209604",
            "unit": "ns",
            "extra": "100 samples\n9736 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.15843,
            "range": "± 570.037",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 1.94668,
            "range": "± 27.5942",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.59561,
            "range": "± 426.246",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 11.4281,
            "range": "± 1.02235",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 8.68913,
            "range": "± 1.06297",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.07548,
            "range": "± 0.105609",
            "unit": "ns",
            "extra": "100 samples\n10775 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.98024,
            "range": "± 334.212",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.92778,
            "range": "± 9.32932",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.61716,
            "range": "± 128.768",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.9217,
            "range": "± 617.421",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.52544,
            "range": "± 582.049",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 15.2451,
            "range": "± 1.22846",
            "unit": "ns",
            "extra": "100 samples\n1515 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 57.8736,
            "range": "± 2.26811",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 7.42586,
            "range": "± 30.8707",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 23.9202,
            "range": "± 1.75558",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 27.216,
            "range": "± 1.52407",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 94.7684,
            "range": "± 3.39149",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 14.0332,
            "range": "± 1.04629",
            "unit": "ns",
            "extra": "100 samples\n1619 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 3.92816,
            "range": "± 200.333",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 1.92818,
            "range": "± 11.7085",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 2.62417,
            "range": "± 100.377",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 10.9627,
            "range": "± 984.147",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 6.78948,
            "range": "± 895.25",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.19991,
            "range": "± 132.8",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.34145,
            "range": "± 146.569",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.0893,
            "range": "± 108.631",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.80194,
            "range": "± 155.282",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 5.13183,
            "range": "± 217.367",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.44801,
            "range": "± 193.176",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.30344,
            "range": "± 218.648",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.0547,
            "range": "± 109.308",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.22074,
            "range": "± 174.689",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 2.982,
            "range": "± 152.634",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.44279,
            "range": "± 808.435",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.9019,
            "range": "± 487.629",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.7123,
            "range": "± 929.539",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 12.3166,
            "range": "± 379.916",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.64207,
            "range": "± 888.825",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 11.591,
            "range": "± 207.983",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.6727,
            "range": "± 708.609",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 13.1614,
            "range": "± 640.185",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.3687,
            "range": "± 401.889",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.8268,
            "range": "± 503.664",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 13.3768,
            "range": "± 976.724",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.6028,
            "range": "± 521.978",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.5058,
            "range": "± 807.692",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.5779,
            "range": "± 772.488",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.4215,
            "range": "± 835.679",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.3874,
            "range": "± 453.401",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.4957,
            "range": "± 1.06286",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.8002,
            "range": "± 854.448",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 29.2647,
            "range": "± 1.20842",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 15.212,
            "range": "± 600.48",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 35.3391,
            "range": "± 1.17664",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.6222,
            "range": "± 874.181",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 28.9049,
            "range": "± 618.985",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 120.964,
            "range": "± 886.815",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.73008,
            "range": "± 130.5",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.83668,
            "range": "± 303.544",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.32999,
            "range": "± 804.077",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.73326,
            "range": "± 270.705",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.62065,
            "range": "± 561.693",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.02974,
            "range": "± 399.433",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.71524,
            "range": "± 326.464",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.85151,
            "range": "± 298.46",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.08321,
            "range": "± 285.849",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.1945,
            "range": "± 335.43",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 19.7754,
            "range": "± 1.79514",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 197.163,
            "range": "± 5.89476",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 24.6374,
            "range": "± 1.93425",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 276.801,
            "range": "± 7.76908",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.7971,
            "range": "± 1.75804",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 197.769,
            "range": "± 6.56504",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 895.815,
            "range": "± 22.3741",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.39703,
            "range": "± 2.20257",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 11.9825,
            "range": "± 3.15799",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 17.5258,
            "range": "± 4.04618",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 12.8162,
            "range": "± 5.61643",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 17.2916,
            "range": "± 7.89835",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 13.7382,
            "range": "± 5.40533",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 14.2281,
            "range": "± 5.6045",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 11.8468,
            "range": "± 3.0144",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 13.0967,
            "range": "± 3.07912",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 13.2714,
            "range": "± 3.88994",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 33.2829,
            "range": "± 12.4456",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 277.426,
            "range": "± 15.8672",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 45.9597,
            "range": "± 9.89549",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 414.325,
            "range": "± 19.5824",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 34.1676,
            "range": "± 12.1094",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 259.062,
            "range": "± 16.1907",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 817.279,
            "range": "± 16.7329",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.32639,
            "range": "± 194.958",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.72656,
            "range": "± 882.096",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 15.115,
            "range": "± 1.17246",
            "unit": "ns",
            "extra": "100 samples\n1505 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.09653,
            "range": "± 0.289525",
            "unit": "ns",
            "extra": "100 samples\n10792 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.25713,
            "range": "± 0.297041",
            "unit": "ns",
            "extra": "100 samples\n9614 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.7701,
            "range": "± 1.93151",
            "unit": "ns",
            "extra": "100 samples\n783 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "b4e2917a93057bbe567a1defbc3f5ef38e9a09dd",
          "message": "Make the conversion and the NIR passes linear, and share values across blocks (#646)",
          "timestamp": "2026-12-24T15:11:19+01:00",
          "tree_id": "0fcaaabcb89ff550694e80c767d1b21cecff513c",
          "url": "https://github.com/nebulastream/nautilus/commit/b4e2917a93057bbe567a1defbc3f5ef38e9a09dd"
        },
        "date": 1798121826303,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.74733,
            "range": "± 363.158",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.34951,
            "range": "± 82.6187",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 32.067,
            "range": "± 3.79049",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 845.258,
            "range": "± 84.0175",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.41367,
            "range": "± 105.611",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.06858,
            "range": "± 186.52",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.36082,
            "range": "± 151.174",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.30396,
            "range": "± 166.006",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.73277,
            "range": "± 220.454",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.46699,
            "range": "± 91.6711",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.15452,
            "range": "± 126.184",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.4981,
            "range": "± 153.942",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.42938,
            "range": "± 83.5027",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.08135,
            "range": "± 405.626",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 31.0106,
            "range": "± 1.86723",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.22159,
            "range": "± 977.817",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 69.0899,
            "range": "± 4.11716",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.04987,
            "range": "± 434.099",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 65.0973,
            "range": "± 4.35781",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 104.114,
            "range": "± 10.0814",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 15.0345,
            "range": "± 1.15509",
            "unit": "ns",
            "extra": "100 samples\n1499 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 1.94477,
            "range": "± 0.229214",
            "unit": "ns",
            "extra": "100 samples\n11215 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.34206,
            "range": "± 0.221347",
            "unit": "ns",
            "extra": "100 samples\n9765 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.797,
            "range": "± 1.51714",
            "unit": "ns",
            "extra": "100 samples\n778 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 52.6284,
            "range": "± 15.7494",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 660.132,
            "range": "± 61.935",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 661.173,
            "range": "± 52.5283",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 12.8918,
            "range": "± 361.686",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 9.7245,
            "range": "± 4.66107",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 63.6922,
            "range": "± 31.2285",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.31943,
            "range": "± 53.1405",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.32511,
            "range": "± 90.0855",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 13.9521,
            "range": "± 424.544",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 16.2386,
            "range": "± 7.4837",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.2154,
            "range": "± 182.592",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.64651,
            "range": "± 124.147",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.44286,
            "range": "± 0.415062",
            "unit": "ns",
            "extra": "100 samples\n11228 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.74571,
            "range": "± 653.383",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.36329,
            "range": "± 39.1572",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 788.897,
            "range": "± 93.3671",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 6.32099,
            "range": "± 752.622",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.27636,
            "range": "± 967.086",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.40406,
            "range": "± 0.242539",
            "unit": "ns",
            "extra": "100 samples\n9797 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.03232,
            "range": "± 531.982",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 1.93892,
            "range": "± 12.896",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.53907,
            "range": "± 527.517",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 11.3473,
            "range": "± 1.17608",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 8.37784,
            "range": "± 460.226",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.03632,
            "range": "± 0.153997",
            "unit": "ns",
            "extra": "100 samples\n11095 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.9192,
            "range": "± 234.836",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.9352,
            "range": "± 20.258",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.64492,
            "range": "± 260.65",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.9044,
            "range": "± 921.1",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.51139,
            "range": "± 415.126",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 15.0838,
            "range": "± 1.04018",
            "unit": "ns",
            "extra": "100 samples\n1512 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 58.5158,
            "range": "± 3.01636",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 7.41111,
            "range": "± 18.8897",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 23.7771,
            "range": "± 2.01953",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 27.3147,
            "range": "± 2.0096",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 95.2418,
            "range": "± 3.68758",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 14.438,
            "range": "± 1.88085",
            "unit": "ns",
            "extra": "100 samples\n1612 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 3.94779,
            "range": "± 266.641",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 1.93219,
            "range": "± 12.8449",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 2.65718,
            "range": "± 226.053",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 11.0275,
            "range": "± 945.166",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 6.57843,
            "range": "± 503.736",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.19442,
            "range": "± 111.065",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.33354,
            "range": "± 123.312",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.09219,
            "range": "± 118.441",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.80131,
            "range": "± 144.521",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 5.16942,
            "range": "± 645.026",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.43122,
            "range": "± 165.343",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.27649,
            "range": "± 159.307",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.04886,
            "range": "± 88.8343",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.28198,
            "range": "± 766.446",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.04992,
            "range": "± 795.462",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.35445,
            "range": "± 143.234",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.892,
            "range": "± 1.13926",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.62214,
            "range": "± 161.115",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 12.2566,
            "range": "± 306.516",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.55179,
            "range": "± 174.675",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 11.601,
            "range": "± 371.439",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.4546,
            "range": "± 177.059",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 12.8767,
            "range": "± 374.513",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.2123,
            "range": "± 482.657",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.6959,
            "range": "± 802.484",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 13.2228,
            "range": "± 493.424",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.5696,
            "range": "± 1.05048",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.369,
            "range": "± 635.66",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.4384,
            "range": "± 981.959",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.1829,
            "range": "± 373.815",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.1713,
            "range": "± 410.265",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.3074,
            "range": "± 987.924",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.5326,
            "range": "± 498.946",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 28.6301,
            "range": "± 802.143",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 15.1774,
            "range": "± 711.453",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 35.0077,
            "range": "± 806.709",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.5871,
            "range": "± 758.262",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 28.6672,
            "range": "± 731.096",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 120.281,
            "range": "± 3.28131",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.76405,
            "range": "± 184.297",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.7601,
            "range": "± 397.969",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.21764,
            "range": "± 879.57",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.61265,
            "range": "± 402.578",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.58076,
            "range": "± 690.266",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.80063,
            "range": "± 388.223",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.68086,
            "range": "± 553.585",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.96208,
            "range": "± 626.545",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.14048,
            "range": "± 380.96",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.13083,
            "range": "± 213.46",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 24.3369,
            "range": "± 4.37192",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 195.01,
            "range": "± 6.0223",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 24.2788,
            "range": "± 1.78226",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 278.384,
            "range": "± 9.10093",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.2144,
            "range": "± 1.25621",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 200.035,
            "range": "± 9.00826",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 828.605,
            "range": "± 17.8108",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.53232,
            "range": "± 3.0855",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 12.4461,
            "range": "± 4.60676",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 17.6362,
            "range": "± 4.72651",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 12.3991,
            "range": "± 3.39196",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 17.1794,
            "range": "± 6.38511",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 13.9887,
            "range": "± 4.51942",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 14.3178,
            "range": "± 4.94362",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 12.1664,
            "range": "± 4.44581",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 13.0302,
            "range": "± 3.11651",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 13.3836,
            "range": "± 5.36848",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 33.3281,
            "range": "± 12.2257",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 276.471,
            "range": "± 14.5404",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 45.9072,
            "range": "± 9.93874",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 412.721,
            "range": "± 19.2916",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 33.6226,
            "range": "± 10.8943",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 259.731,
            "range": "± 17.4522",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 829.404,
            "range": "± 21.8454",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 737.179,
            "range": "± 74.4799",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.8003,
            "range": "± 200.351",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 4.99698,
            "range": "± 415.515",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.88115,
            "range": "± 207.819",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.34838,
            "range": "± 273.35",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.01272,
            "range": "± 265.447",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.28353,
            "range": "± 239.735",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.07574,
            "range": "± 248.355",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.06025,
            "range": "± 314.913",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.6374,
            "range": "± 118.075",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.4293,
            "range": "± 2.69479",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 626.281,
            "range": "± 37.5213",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 20.7043,
            "range": "± 1.48632",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 919.828,
            "range": "± 166.006",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.0513,
            "range": "± 1.25943",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 210.443,
            "range": "± 22.8042",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 775.084,
            "range": "± 84.8155",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "e1d2dd780194e42d8fb766153a2cd506c0296783",
          "message": "Explore several branches in one tracing pass (#648)",
          "timestamp": "2026-12-24T21:12:01+01:00",
          "tree_id": "9c034d6edb40f31d7f45d36c5b27e21ca13420c2",
          "url": "https://github.com/nebulastream/nautilus/commit/e1d2dd780194e42d8fb766153a2cd506c0296783"
        },
        "date": 1798144112233,
        "tool": "catch2",
        "benches": [
          {
            "name": "exec_mlir_add",
            "value": 3.62665,
            "range": "± 0.355983",
            "unit": "ns",
            "extra": "100 samples\n7077 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 6.31128,
            "range": "± 1.35481",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.50236,
            "range": "± 89.4742",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 920.996,
            "range": "± 108.088",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 14.1457,
            "range": "± 1.62321",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.28416,
            "range": "± 904.655",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 3.46241,
            "range": "± 0.532463",
            "unit": "ns",
            "extra": "100 samples\n6308 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.52123,
            "range": "± 305.882",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.1449,
            "range": "± 24.1943",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 17.9918,
            "range": "± 1.90966",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 18.0034,
            "range": "± 1.46782",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 15.9282,
            "range": "± 3.0609",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.86064,
            "range": "± 0.233203",
            "unit": "ns",
            "extra": "100 samples\n7000 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.33288,
            "range": "± 277.607",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.10843,
            "range": "± 89.2045",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.86861,
            "range": "± 48.8974",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 17.0032,
            "range": "± 606.803",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 10.8942,
            "range": "± 580.641",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 16.3655,
            "range": "± 0.685469",
            "unit": "ns",
            "extra": "100 samples\n1213 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 62.9361,
            "range": "± 1.94969",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 8.02053,
            "range": "± 30.1634",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 25.9931,
            "range": "± 1.95486",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 29.4302,
            "range": "± 1.0785",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 101.979,
            "range": "± 3.41488",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 15.261,
            "range": "± 1.31856",
            "unit": "ns",
            "extra": "100 samples\n1302 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 4.40829,
            "range": "± 606.055",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.08448,
            "range": "± 16.6599",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 2.91618,
            "range": "± 126.817",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 17.1104,
            "range": "± 668.037",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 10.8344,
            "range": "± 286.669",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.50645,
            "range": "± 1.21284",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.66305,
            "range": "± 1.26757",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.27092,
            "range": "± 25.7489",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.04001,
            "range": "± 29.3936",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 5.63111,
            "range": "± 43.6796",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.75879,
            "range": "± 29.5843",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.94654,
            "range": "± 1.08805",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.37932,
            "range": "± 1.17107",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.6356,
            "range": "± 1.1031",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.39295,
            "range": "± 1.39487",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.80435,
            "range": "± 1.2452",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 16.975,
            "range": "± 920.068",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.98271,
            "range": "± 154.395",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 13.7872,
            "range": "± 975.648",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.03556,
            "range": "± 1.46758",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 13.1257,
            "range": "± 1.43546",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 18.821,
            "range": "± 103.559",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 14.7679,
            "range": "± 1.48202",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 15.9434,
            "range": "± 10.2294",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 15.129,
            "range": "± 785.658",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 14.6793,
            "range": "± 1.35665",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 14.9862,
            "range": "± 892.021",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 14.815,
            "range": "± 1.06665",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 14.9927,
            "range": "± 1.24782",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 15.3439,
            "range": "± 5.47566",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 14.719,
            "range": "± 1.24029",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 14.596,
            "range": "± 677.973",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 16.0661,
            "range": "± 1.02017",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 31.3576,
            "range": "± 993.874",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 16.9561,
            "range": "± 1.84672",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 38.1548,
            "range": "± 775.913",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 16.0971,
            "range": "± 759.329",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 31.5075,
            "range": "± 1.27514",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 135.728,
            "range": "± 2.81166",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.66149,
            "range": "± 118.093",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.43214,
            "range": "± 240.226",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 7.04235,
            "range": "± 1.12463",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.44572,
            "range": "± 406.843",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.22836,
            "range": "± 577.923",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.48037,
            "range": "± 275.417",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.17864,
            "range": "± 335.433",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.23014,
            "range": "± 254.409",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.60823,
            "range": "± 297.649",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.90049,
            "range": "± 178.31",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 19.6912,
            "range": "± 2.59232",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 198.906,
            "range": "± 8.27639",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 26.0249,
            "range": "± 3.50282",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 283.712,
            "range": "± 5.73423",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 19.7238,
            "range": "± 2.33024",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 203.724,
            "range": "± 4.4467",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 836.53,
            "range": "± 15.5311",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 12.4809,
            "range": "± 2.58391",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 16.5271,
            "range": "± 4.09349",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 22.7764,
            "range": "± 5.14548",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 16.7316,
            "range": "± 4.01616",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 35.2132,
            "range": "± 127.573",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 18.7241,
            "range": "± 4.10249",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 19.4495,
            "range": "± 6.99695",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 16.3438,
            "range": "± 3.44868",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 17.9104,
            "range": "± 4.58186",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 17.957,
            "range": "± 4.88094",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 41.2234,
            "range": "± 10.8365",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 299.094,
            "range": "± 13.4789",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 53.1349,
            "range": "± 10.1798",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 591.756,
            "range": "± 1.3506",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 39.4707,
            "range": "± 8.38993",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 286.608,
            "range": "± 11.9092",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 896.197,
            "range": "± 12.4029",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 4.03984,
            "range": "± 213.359",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.73791,
            "range": "± 187.447",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 37.2561,
            "range": "± 2.63061",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 16.2564,
            "range": "± 0.921916",
            "unit": "ns",
            "extra": "100 samples\n1204 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.74521,
            "range": "± 0.691423",
            "unit": "ns",
            "extra": "100 samples\n6869 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.17201,
            "range": "± 0.485206",
            "unit": "ns",
            "extra": "100 samples\n6308 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 33.3657,
            "range": "± 2.33249",
            "unit": "ns",
            "extra": "100 samples\n619 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 798.242,
            "range": "± 76.5403",
            "unit": "ns",
            "extra": "100 samples\n26 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.81296,
            "range": "± 127.631",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.02003,
            "range": "± 740.37",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.86339,
            "range": "± 128.516",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.56167,
            "range": "± 564.995",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.08403,
            "range": "± 222.402",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.34785,
            "range": "± 191.49",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 2.95385,
            "range": "± 348.212",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.3203,
            "range": "± 346.699",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.81497,
            "range": "± 119.923",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.0901,
            "range": "± 1.67392",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 751.614,
            "range": "± 10.3872",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 22.3694,
            "range": "± 3.6979",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1009.18,
            "range": "± 30485.5",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.651,
            "range": "± 1.83298",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 217.908,
            "range": "± 21.9482",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 815.742,
            "range": "± 61.7479",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 935.916,
            "range": "± 166.247",
            "unit": "ns",
            "extra": "100 samples\n22 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.5443,
            "range": "± 74.7461",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.40548,
            "range": "± 149.569",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.54345,
            "range": "± 112.499",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.6565,
            "range": "± 372.978",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.95212,
            "range": "± 193.802",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.6729,
            "range": "± 131.923",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.32167,
            "range": "± 111.126",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.68226,
            "range": "± 149.238",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.64967,
            "range": "± 142.137",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.72938,
            "range": "± 707.508",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 36.3707,
            "range": "± 1.68053",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 9.03695,
            "range": "± 990.503",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 83.3565,
            "range": "± 4.97607",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 8.25822,
            "range": "± 886.333",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 75.9988,
            "range": "± 5.26587",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 109.785,
            "range": "± 4.74436",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 43.3566,
            "range": "± 8.57317",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 718.587,
            "range": "± 21.7465",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 722.217,
            "range": "± 23.6132",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 14.3733,
            "range": "± 526.722",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 16.7526,
            "range": "± 2.80253",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 62.6194,
            "range": "± 22.9868",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.60725,
            "range": "± 1.36451",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.60965,
            "range": "± 1.30937",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 15.8775,
            "range": "± 1.52403",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 23.9954,
            "range": "± 12.0568",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.38478,
            "range": "± 1.094",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.8062,
            "range": "± 89.9462",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "f9c0c46540c74ef454a68bf3445d116213e41d97",
          "message": "Give every loop one header and one back edge (#649)",
          "timestamp": "2026-12-24T22:01:51+01:00",
          "tree_id": "a88bee16a4504a58bfe4e999a9af99d1076e91b6",
          "url": "https://github.com/nebulastream/nautilus/commit/f9c0c46540c74ef454a68bf3445d116213e41d97"
        },
        "date": 1798146396187,
        "tool": "catch2",
        "benches": [
          {
            "name": "tiered_twotier_addOne",
            "value": 40.0539,
            "range": "± 16.832",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 543.191,
            "range": "± 81.294",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 547.923,
            "range": "± 86.4517",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 16.9065,
            "range": "± 672.994",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 11.5813,
            "range": "± 6.30647",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 56.3984,
            "range": "± 27.3909",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.1759,
            "range": "± 131.229",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.18222,
            "range": "± 138.573",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 19.3344,
            "range": "± 740.819",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 21.5692,
            "range": "± 10.3548",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 1.8399,
            "range": "± 99.904",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 1.96496,
            "range": "± 99.3337",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 1.76192,
            "range": "± 156.245",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.41488,
            "range": "± 214.04",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 4.83924,
            "range": "± 313.46",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.49981,
            "range": "± 551.569",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.11923,
            "range": "± 497.443",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 1.72958,
            "range": "± 179.618",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 2.79459,
            "range": "± 48.6439",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 2.57984,
            "range": "± 209.282",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 2.85031,
            "range": "± 237.113",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 13.2736,
            "range": "± 600.905",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.36157,
            "range": "± 409.348",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 12.1527,
            "range": "± 2.09448",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.00333,
            "range": "± 42.3309",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 11.8498,
            "range": "± 1.99046",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 15.7334,
            "range": "± 1.07809",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 17.6607,
            "range": "± 9.36815",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 17.2812,
            "range": "± 629.498",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 16.8035,
            "range": "± 845.173",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 15.8184,
            "range": "± 1.44878",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 16.4898,
            "range": "± 3.44594",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 16.1159,
            "range": "± 737.268",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 15.8501,
            "range": "± 540.233",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 16.397,
            "range": "± 1.09053",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 16.1644,
            "range": "± 1.92229",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 16.9951,
            "range": "± 3.35147",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 17.1644,
            "range": "± 755.504",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 30.1298,
            "range": "± 2.37435",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 17.5419,
            "range": "± 771.901",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 35.9264,
            "range": "± 923.769",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 18.2105,
            "range": "± 1.3743",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 31.7646,
            "range": "± 2.18363",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 114.485,
            "range": "± 2.35545",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.35274,
            "range": "± 113.613",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 2.8784,
            "range": "± 301.801",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 5.31709,
            "range": "± 719.616",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 2.7888,
            "range": "± 376.423",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 4.1211,
            "range": "± 502.45",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.01311,
            "range": "± 343.795",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 3.62651,
            "range": "± 546.142",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 3.66785,
            "range": "± 380.795",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.0781,
            "range": "± 338.084",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.45068,
            "range": "± 321.179",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 14.3921,
            "range": "± 2.80801",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 159.607,
            "range": "± 15.8947",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 18.2744,
            "range": "± 2.71762",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 216.649,
            "range": "± 12.1047",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 14.5787,
            "range": "± 2.41465",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 159.497,
            "range": "± 10.4988",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 791.5,
            "range": "± 17.6607",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 12.1574,
            "range": "± 5.71702",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 14.6981,
            "range": "± 7.16543",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 19.0455,
            "range": "± 7.28757",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 14.8469,
            "range": "± 6.72761",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 18.3318,
            "range": "± 8.06327",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 15.8737,
            "range": "± 6.44619",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 16.3275,
            "range": "± 7.01061",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 14.8253,
            "range": "± 6.07078",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 15.8308,
            "range": "± 6.8523",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 14.9073,
            "range": "± 6.93528",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 30.3169,
            "range": "± 12.5816",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 219.29,
            "range": "± 19.1359",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 41.5007,
            "range": "± 13.3795",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 340.495,
            "range": "± 28.5252",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 31.5277,
            "range": "± 12.6549",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 218.069,
            "range": "± 20.3235",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 746.88,
            "range": "± 21.0152",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 2.89654,
            "range": "± 207.185",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 2.62553,
            "range": "± 202.181",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 31.2587,
            "range": "± 2.35803",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.47352,
            "range": "± 1.31126",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.38879,
            "range": "± 163.677",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 590.394,
            "range": "± 61.0576",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.47551,
            "range": "± 167.601",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 3.83731,
            "range": "± 507.424",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.46549,
            "range": "± 166.151",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 2.52757,
            "range": "± 331.454",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.56083,
            "range": "± 219.227",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 1.87138,
            "range": "± 259.888",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 2.63263,
            "range": "± 315.884",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 1.71201,
            "range": "± 183.022",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.37303,
            "range": "± 171.477",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 13.5588,
            "range": "± 2.47479",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 590.42,
            "range": "± 18.1209",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 16.3859,
            "range": "± 2.80544",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 756.101,
            "range": "± 22.9625",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 13.7746,
            "range": "± 2.73918",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 169.005,
            "range": "± 21.185",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 648.465,
            "range": "± 99.544",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 13.0869,
            "range": "± 1.75172",
            "unit": "ns",
            "extra": "100 samples\n1653 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 1.50956,
            "range": "± 0.281786",
            "unit": "ns",
            "extra": "100 samples\n14524 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 1.45623,
            "range": "± 0.0299335",
            "unit": "ns",
            "extra": "100 samples\n14352 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 23.5217,
            "range": "± 1.01229",
            "unit": "ns",
            "extra": "100 samples\n894 iterations"
          },
          {
            "name": "ir_add",
            "value": 696.053,
            "range": "± 61.4507",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.21488,
            "range": "± 108.261",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 1.71208,
            "range": "± 170.783",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.2112,
            "range": "± 131.097",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 1.95567,
            "range": "± 247.719",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.53376,
            "range": "± 200.615",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.35786,
            "range": "± 154.646",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 0.960327,
            "range": "± 0.08710899999999999",
            "unit": "us",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.32103,
            "range": "± 155.729",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.24952,
            "range": "± 128.602",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 3.18675,
            "range": "± 455.865",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 28.034,
            "range": "± 3.40919",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 6.26982,
            "range": "± 828.89",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 61.7159,
            "range": "± 6.09478",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 5.76767,
            "range": "± 743.011",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 58.7943,
            "range": "± 6.98677",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 69.6447,
            "range": "± 6.01879",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 1.78171,
            "range": "± 0.142155",
            "unit": "ns",
            "extra": "100 samples\n14437 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 4.48723,
            "range": "± 533.534",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.63536,
            "range": "± 33.5221",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 739.122,
            "range": "± 84.414",
            "unit": "ns",
            "extra": "100 samples\n34 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 11.4182,
            "range": "± 1.75181",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 5.89041,
            "range": "± 340.962",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 1.74336,
            "range": "± 0.42185",
            "unit": "ns",
            "extra": "100 samples\n13849 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 4.22083,
            "range": "± 568.876",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.41981,
            "range": "± 29.6957",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 15.6584,
            "range": "± 1.42587",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 17.9412,
            "range": "± 1.02809",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 13.3875,
            "range": "± 1.11025",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 1.93503,
            "range": "± 0.193214",
            "unit": "ns",
            "extra": "100 samples\n14632 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.67132,
            "range": "± 558.488",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.3976,
            "range": "± 27.9978",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 4.858,
            "range": "± 832.672",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 17.2326,
            "range": "± 1.11582",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.94907,
            "range": "± 963.476",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 12.348,
            "range": "± 0.507374",
            "unit": "ns",
            "extra": "100 samples\n1716 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 37.9751,
            "range": "± 3.55678",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 6.78619,
            "range": "± 189.125",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 18.02,
            "range": "± 1.87421",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 22.5448,
            "range": "± 1.36519",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 69.9497,
            "range": "± 2.55505",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 13.6283,
            "range": "± 0.975484",
            "unit": "ns",
            "extra": "100 samples\n1590 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 3.56508,
            "range": "± 125",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.34194,
            "range": "± 20.3575",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 4.77908,
            "range": "± 312.417",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 12.0253,
            "range": "± 1.37719",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 6.66769,
            "range": "± 837.942",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "06ec710e0478d991d2f7bf9a27d4432d6404dda0",
          "message": "Make AsmJit's work per instruction cheaper (#651)\n\nCo-authored-by: Claude <noreply@anthropic.com>",
          "timestamp": "2026-12-25T09:10:37Z",
          "tree_id": "caea0898c53bdf92cf644e5ad1e431749fea8972",
          "url": "https://github.com/nebulastream/nautilus/commit/06ec710e0478d991d2f7bf9a27d4432d6404dda0"
        },
        "date": 1798190131166,
        "tool": "catch2",
        "benches": [
          {
            "name": "exec_tbc_addOne",
            "value": 14.9067,
            "range": "± 0.776727",
            "unit": "ns",
            "extra": "100 samples\n1600 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 1.90908,
            "range": "± 0.235673",
            "unit": "ns",
            "extra": "100 samples\n11478 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.33848,
            "range": "± 0.220546",
            "unit": "ns",
            "extra": "100 samples\n11095 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.6499,
            "range": "± 1.45054",
            "unit": "ns",
            "extra": "100 samples\n819 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.16548,
            "range": "± 122.654",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.31347,
            "range": "± 126.634",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.06682,
            "range": "± 106.68",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.77038,
            "range": "± 159.677",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 5.08263,
            "range": "± 165.592",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.4046,
            "range": "± 160.112",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.24479,
            "range": "± 192.173",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.0245,
            "range": "± 96.3214",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.18272,
            "range": "± 149.534",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 2.9448,
            "range": "± 144.048",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.32818,
            "range": "± 139.467",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.7302,
            "range": "± 200.621",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.58967,
            "range": "± 161.492",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 12.1106,
            "range": "± 167.983",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.51574,
            "range": "± 167.024",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 11.4848,
            "range": "± 208.771",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.1703,
            "range": "± 199.809",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 12.9415,
            "range": "± 402.354",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 13.1739,
            "range": "± 401.814",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 13.497,
            "range": "± 390.076",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 13.062,
            "range": "± 413.486",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 13.3497,
            "range": "± 377.938",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 13.2611,
            "range": "± 369.443",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 13.3468,
            "range": "± 443.005",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 13.1523,
            "range": "± 401.145",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 13.1025,
            "range": "± 375.497",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 13.0751,
            "range": "± 404.43",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 14.4448,
            "range": "± 421.313",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 28.1411,
            "range": "± 597.068",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 14.9937,
            "range": "± 408.563",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 34.5406,
            "range": "± 776.098",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 14.2518,
            "range": "± 199.504",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 28.0106,
            "range": "± 496.013",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 115.581,
            "range": "± 2.03115",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.48699,
            "range": "± 100.535",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.05517,
            "range": "± 157.229",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 5.91811,
            "range": "± 441.851",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.0023,
            "range": "± 239.21",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 4.54187,
            "range": "± 284.631",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.0981,
            "range": "± 239.178",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 3.70516,
            "range": "± 352.724",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 3.7113,
            "range": "± 296.971",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.24036,
            "range": "± 246.603",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.56127,
            "range": "± 220.183",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 16.7644,
            "range": "± 1.26707",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 177.059,
            "range": "± 6.21851",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 21.4316,
            "range": "± 1.2133",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 253.323,
            "range": "± 5.91612",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 17.2758,
            "range": "± 1.66014",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 180.312,
            "range": "± 6.25398",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 754.201,
            "range": "± 12.1631",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 8.02449,
            "range": "± 1.12424",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 11.1728,
            "range": "± 1.94624",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 16.4062,
            "range": "± 2.5981",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 11.4249,
            "range": "± 1.41823",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 15.9389,
            "range": "± 3.29534",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 13.3131,
            "range": "± 2.14435",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 13.4056,
            "range": "± 3.10367",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 10.9101,
            "range": "± 1.47156",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 12.1118,
            "range": "± 1.66284",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 12.23,
            "range": "± 1.46002",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 29.2072,
            "range": "± 5.21301",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 247.786,
            "range": "± 8.51392",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 40.2666,
            "range": "± 5.87135",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 370.403,
            "range": "± 13.1846",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 29.9369,
            "range": "± 7.33837",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 234.139,
            "range": "± 11.493",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 729.891,
            "range": "± 14.6909",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.34611,
            "range": "± 0.214973",
            "unit": "ns",
            "extra": "100 samples\n11706 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.5556,
            "range": "± 397.897",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.34917,
            "range": "± 36.4763",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 765.103,
            "range": "± 19.5767",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 6.30588,
            "range": "± 776.779",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.00861,
            "range": "± 180.618",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.354,
            "range": "± 0.278531",
            "unit": "ns",
            "extra": "100 samples\n10413 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.03555,
            "range": "± 479.655",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 1.93996,
            "range": "± 9.05637",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.63365,
            "range": "± 579.598",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 11.8308,
            "range": "± 682.155",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 8.51957,
            "range": "± 1.00715",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.06965,
            "range": "± 0.161926",
            "unit": "ns",
            "extra": "100 samples\n11471 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.93828,
            "range": "± 225.435",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.93127,
            "range": "± 12.4034",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.61035,
            "range": "± 109.791",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.9353,
            "range": "± 874.377",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.5339,
            "range": "± 428.418",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 14.9825,
            "range": "± 1.11202",
            "unit": "ns",
            "extra": "100 samples\n1558 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 57.8767,
            "range": "± 2.09694",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 7.42373,
            "range": "± 47.5616",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 23.5669,
            "range": "± 1.09931",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 26.8523,
            "range": "± 1.79684",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 94.6459,
            "range": "± 3.06093",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 13.9205,
            "range": "± 0.748518",
            "unit": "ns",
            "extra": "100 samples\n1721 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 3.94583,
            "range": "± 278.564",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 1.92941,
            "range": "± 13.6163",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 2.64564,
            "range": "± 174.817",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 10.9842,
            "range": "± 1.02017",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 6.52519,
            "range": "± 391.876",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_add",
            "value": 810.295,
            "range": "± 60.5273",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.40326,
            "range": "± 115.362",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.1516,
            "range": "± 187.34",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.35695,
            "range": "± 93.4538",
            "unit": "us",
            "extra": "100 samples\n19 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.34714,
            "range": "± 166.069",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.69667,
            "range": "± 110.269",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.48934,
            "range": "± 98.4855",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.12417,
            "range": "± 62.2954",
            "unit": "us",
            "extra": "100 samples\n22 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.48749,
            "range": "± 110.547",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.44806,
            "range": "± 98.911",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.31655,
            "range": "± 631.637",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 31.8026,
            "range": "± 2.41916",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.55342,
            "range": "± 622.106",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 73.694,
            "range": "± 3.70383",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.09149,
            "range": "± 1.02269",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 67.6007,
            "range": "± 4.39695",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 106.787,
            "range": "± 5.53734",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.3069,
            "range": "± 820.809",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.62049,
            "range": "± 32.2074",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.57504,
            "range": "± 206.502",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.47578,
            "range": "± 179.169",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 31.5606,
            "range": "± 3.22807",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 54.6521,
            "range": "± 26.9684",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 668.904,
            "range": "± 66.3919",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 673.524,
            "range": "± 65.7792",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 12.794,
            "range": "± 325.147",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 9.72062,
            "range": "± 2.96795",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 60.7336,
            "range": "± 16.0265",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.32622,
            "range": "± 44.2136",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.3249,
            "range": "± 34.9206",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 13.8676,
            "range": "± 613.978",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 16.2172,
            "range": "± 7.82427",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 713.535,
            "range": "± 60.0432",
            "unit": "ns",
            "extra": "100 samples\n34 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.81937,
            "range": "± 150.331",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 4.92899,
            "range": "± 520.085",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.81898,
            "range": "± 135.979",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.26532,
            "range": "± 225.803",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.09975,
            "range": "± 186.617",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.42489,
            "range": "± 182.11",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 2.91845,
            "range": "± 187.562",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.11212,
            "range": "± 174.864",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.71486,
            "range": "± 142.415",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.5006,
            "range": "± 934.789",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 610.625,
            "range": "± 14.2728",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 20.4388,
            "range": "± 1.14908",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 839.64,
            "range": "± 20.472",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.1667,
            "range": "± 2.74606",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 207.578,
            "range": "± 14.9011",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 783.893,
            "range": "± 92.6795",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "b38bbef0a35d55bdab922b249f457eddf4623f75",
          "message": "Make calls cheaper to compile in the asmjit backend (#652)\n\nA call cost about 8,660 instructions in the backend, and one that may throw\nabout 24,000. Much of that was not about the call:\n\n- Each `InvokeNode` held its own `FuncDetail` of 668 bytes, computed from the\n  signature. That also made the node too large for the slabs of the\n  allocator, so it was a `malloc`. The calls with one signature now share the\n  detail, and the lowering describes each signature once.\n- A constant argument, and the target that a call that may throw passes to its\n  capture thunk, got a virtual register, which was then moved into the\n  argument register. It stays an immediate now, and `emitPreCall()` writes it\n  into the argument register after allocation.\n- The search for the calls that a register lives across started at the first\n  call of the function for every register. It now starts where the search for\n  the previous register ended.\n\n`calls 1000` of the latency corpus: 12.99M to 9.72M instructions, the backend's\npart -38%, code size -12%. With a callee that may throw and two constant\narguments, 1,000 calls take 12.8M instead of 24.1M instructions in the\nbackend. The code of the other functions keeps its size.\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQxfdmtmLXHC3gaZM9v",
          "timestamp": "2026-12-25T12:01:04Z",
          "tree_id": "ce9b5da7242799d6346b339ae60c12cc034fd3e6",
          "url": "https://github.com/nebulastream/nautilus/commit/b38bbef0a35d55bdab922b249f457eddf4623f75"
        },
        "date": 1798200336765,
        "tool": "catch2",
        "benches": [
          {
            "name": "comp_mlir_add",
            "value": 2.15999,
            "range": "± 133.086",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.30054,
            "range": "± 127.148",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.05419,
            "range": "± 107.185",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.75783,
            "range": "± 146.256",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 5.09736,
            "range": "± 211.513",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.41328,
            "range": "± 178.755",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.27005,
            "range": "± 212.475",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.02082,
            "range": "± 106.67",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.19285,
            "range": "± 169.605",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 2.94582,
            "range": "± 161.069",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.32749,
            "range": "± 149.648",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 14.9526,
            "range": "± 175.217",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.58649,
            "range": "± 161.579",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 12.4219,
            "range": "± 202.127",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.51837,
            "range": "± 176.594",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 11.6822,
            "range": "± 233.027",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 16.5489,
            "range": "± 167.841",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 55.945,
            "range": "± 28.1349",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 678.866,
            "range": "± 53.3291",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 685.774,
            "range": "± 74.6557",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 13.2089,
            "range": "± 387.446",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 9.43448,
            "range": "± 1.6571",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 63.7493,
            "range": "± 38.7958",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.34366,
            "range": "± 103.372",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.33868,
            "range": "± 98.4527",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 14.1072,
            "range": "± 451.444",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 16.1105,
            "range": "± 9.09934",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 702.235,
            "range": "± 75.085",
            "unit": "ns",
            "extra": "100 samples\n33 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.83271,
            "range": "± 161.759",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 4.95227,
            "range": "± 752.096",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.78467,
            "range": "± 129.888",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.40211,
            "range": "± 364.213",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.98077,
            "range": "± 169.297",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.40331,
            "range": "± 175.145",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.15079,
            "range": "± 270.348",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.14739,
            "range": "± 156.517",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.71533,
            "range": "± 169.066",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 16.5055,
            "range": "± 1.08837",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 604.809,
            "range": "± 19.2554",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 21.0638,
            "range": "± 3.6605",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 830.392,
            "range": "± 14.3162",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.2416,
            "range": "± 1.35752",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 198.805,
            "range": "± 9.13515",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 780.232,
            "range": "± 78.0753",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 14.8505,
            "range": "± 0.929314",
            "unit": "ns",
            "extra": "100 samples\n1462 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 1.92391,
            "range": "± 0.282529",
            "unit": "ns",
            "extra": "100 samples\n10949 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 2.29858,
            "range": "± 0.18234",
            "unit": "ns",
            "extra": "100 samples\n9648 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 28.6861,
            "range": "± 1.82858",
            "unit": "ns",
            "extra": "100 samples\n784 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.37372,
            "range": "± 229.885",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.63388,
            "range": "± 133.882",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.71892,
            "range": "± 213.736",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.35745,
            "range": "± 189.345",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 31.9624,
            "range": "± 3.71096",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 2.38717,
            "range": "± 0.338005",
            "unit": "ns",
            "extra": "100 samples\n11206 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.89858,
            "range": "± 1.06833",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.35945,
            "range": "± 37.6321",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 795.292,
            "range": "± 113.07",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 6.4159,
            "range": "± 1.14643",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.20677,
            "range": "± 768.139",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 2.40562,
            "range": "± 0.145197",
            "unit": "ns",
            "extra": "100 samples\n9937 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.05025,
            "range": "± 160.575",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 1.94783,
            "range": "± 13.659",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 5.60573,
            "range": "± 439.132",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 11.5562,
            "range": "± 1.20619",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 8.66264,
            "range": "± 1.07737",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.04362,
            "range": "± 0.0757564",
            "unit": "ns",
            "extra": "100 samples\n11308 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 3.91088,
            "range": "± 230.026",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 1.92568,
            "range": "± 11.216",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 2.64637,
            "range": "± 249.639",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 10.9501,
            "range": "± 841.311",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 6.509,
            "range": "± 517.992",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 15.2589,
            "range": "± 1.50977",
            "unit": "ns",
            "extra": "100 samples\n1494 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 57.8155,
            "range": "± 2.60593",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 7.40904,
            "range": "± 38.3033",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 23.3921,
            "range": "± 286.453",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 27.0303,
            "range": "± 1.80455",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 94.613,
            "range": "± 3.05118",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 14.3834,
            "range": "± 1.35245",
            "unit": "ns",
            "extra": "100 samples\n1604 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 3.94545,
            "range": "± 300.904",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 1.92668,
            "range": "± 12.4446",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 2.66178,
            "range": "± 243.011",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 11.0014,
            "range": "± 1.04975",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 6.61712,
            "range": "± 591.857",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_add",
            "value": 788.154,
            "range": "± 50.4722",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.36838,
            "range": "± 139.569",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.15511,
            "range": "± 160.78",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.35763,
            "range": "± 106.031",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.44245,
            "range": "± 248.604",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 1.81092,
            "range": "± 176.385",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.53719,
            "range": "± 166.947",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.12604,
            "range": "± 68.225",
            "unit": "us",
            "extra": "100 samples\n21 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.51119,
            "range": "± 127.91",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.53598,
            "range": "± 206.577",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.01261,
            "range": "± 398.081",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 32.5994,
            "range": "± 2.79694",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.89363,
            "range": "± 1.45889",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 76.4816,
            "range": "± 4.98413",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.39944,
            "range": "± 846.308",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 69.9647,
            "range": "± 4.12742",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 110.523,
            "range": "± 9.69216",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "1c3fe84e8615ced415028d0ecef8e20cb33acdca",
          "message": "Fix wrong results of hoisted loop invariants in the asmjit backend (#653)\n\nLoop invariants are computed at the end of the block that enters the loop.\nThe analysis that counts uses walked over that block's own instructions and\ntook the invariants in behind the last one, so it never saw them when the\nlast one is the only one. Their operands then missed a use: a register was\ngiven away while the loop still needed it (a wrong result), or a product\nwas taken for the index of an address alone and never computed (\"used\nbefore it is lowered\").\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQvBZmNkbUjNJKqqDJP",
          "timestamp": "2026-12-25T12:36:50Z",
          "tree_id": "f282788437a9b94cb498b5d89b90d38a3dd243a7",
          "url": "https://github.com/nebulastream/nautilus/commit/1c3fe84e8615ced415028d0ecef8e20cb33acdca"
        },
        "date": 1798202529346,
        "tool": "catch2",
        "benches": [
          {
            "name": "tiered_twotier_addOne",
            "value": 79.8618,
            "range": "± 22.0297",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 667.443,
            "range": "± 58.8008",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 674.625,
            "range": "± 58.9684",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 21.2197,
            "range": "± 722.786",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 23.8161,
            "range": "± 6.29096",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 156.981,
            "range": "± 100.278",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.49312,
            "range": "± 131.861",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.47614,
            "range": "± 132.685",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 22.486,
            "range": "± 578.656",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 61.3656,
            "range": "± 16.6045",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.0422,
            "range": "± 0.114686",
            "unit": "ns",
            "extra": "100 samples\n8394 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.71674,
            "range": "± 953.465",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.89569,
            "range": "± 27.2015",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 963.728,
            "range": "± 126.53",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 18.8904,
            "range": "± 1.75931",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.71968,
            "range": "± 946.346",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.22491,
            "range": "± 0.748792",
            "unit": "ns",
            "extra": "100 samples\n7712 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.37481,
            "range": "± 1.22591",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.72983,
            "range": "± 274.515",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 24.5709,
            "range": "± 4.78331",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 27.1506,
            "range": "± 3.39506",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 18.8127,
            "range": "± 2.62952",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.51878,
            "range": "± 0.417835",
            "unit": "ns",
            "extra": "100 samples\n8458 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.87738,
            "range": "± 468.138",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.59213,
            "range": "± 59.0917",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 6.3252,
            "range": "± 332.956",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 25.367,
            "range": "± 1.81326",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 11.5092,
            "range": "± 756.32",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 25.0546,
            "range": "± 3.54539",
            "unit": "ns",
            "extra": "100 samples\n1187 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 87.3186,
            "range": "± 11.979",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 10.1008,
            "range": "± 44.5126",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 37.3449,
            "range": "± 3.49493",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 42.4655,
            "range": "± 4.72622",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 112.634,
            "range": "± 7.55138",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 24.5823,
            "range": "± 3.67156",
            "unit": "ns",
            "extra": "100 samples\n1251 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 4.93361,
            "range": "± 798.106",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.6058,
            "range": "± 30.1299",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 6.39511,
            "range": "± 547.931",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 25.6751,
            "range": "± 2.47377",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 12.0759,
            "range": "± 1.9165",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 22.4596,
            "range": "± 3.5085",
            "unit": "ns",
            "extra": "100 samples\n1380 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.48622,
            "range": "± 0.360569",
            "unit": "ns",
            "extra": "100 samples\n8459 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.86007,
            "range": "± 0.458044",
            "unit": "ns",
            "extra": "100 samples\n7749 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 41.5536,
            "range": "± 4.74391",
            "unit": "ns",
            "extra": "100 samples\n744 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.34354,
            "range": "± 106.109",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.52539,
            "range": "± 109.745",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.24116,
            "range": "± 95.0533",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.09874,
            "range": "± 127.768",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.27011,
            "range": "± 185.006",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.08084,
            "range": "± 204.489",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 6.97558,
            "range": "± 4.76961",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.72514,
            "range": "± 5.14054",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 4.19826,
            "range": "± 4.90319",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.91339,
            "range": "± 5.1628",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.57586,
            "range": "± 4.96709",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 22.263,
            "range": "± 5.69414",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.79152,
            "range": "± 4.89555",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 17.7102,
            "range": "± 4.59777",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.18803,
            "range": "± 143.868",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 17.0707,
            "range": "± 6.32474",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 27.4818,
            "range": "± 6.02285",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 22.1332,
            "range": "± 7.04599",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 22.5723,
            "range": "± 6.78693",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 23.0841,
            "range": "± 6.6039",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 22.0606,
            "range": "± 5.62891",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 22.8806,
            "range": "± 6.65094",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 22.4971,
            "range": "± 5.82471",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 22.5683,
            "range": "± 6.04857",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 22.0668,
            "range": "± 5.18936",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 22.4291,
            "range": "± 6.79829",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 22.7572,
            "range": "± 7.45348",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 24.3751,
            "range": "± 6.19888",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 45.6034,
            "range": "± 7.42285",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 25.7416,
            "range": "± 6.8133",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 54.526,
            "range": "± 5.21534",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 24.0264,
            "range": "± 6.21436",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 45.5738,
            "range": "± 7.75014",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 174.729,
            "range": "± 4.94217",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.25143,
            "range": "± 151.653",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.69845,
            "range": "± 411.027",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.79018,
            "range": "± 944.744",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.6825,
            "range": "± 421.474",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.94998,
            "range": "± 614.163",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.9235,
            "range": "± 472.024",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.90748,
            "range": "± 572.066",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.60408,
            "range": "± 511.32",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 5.02334,
            "range": "± 630.599",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.99086,
            "range": "± 357.378",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 23.4164,
            "range": "± 2.14725",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 252.974,
            "range": "± 19.0715",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 30.4471,
            "range": "± 3.98037",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 344.662,
            "range": "± 9.66818",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 23.9329,
            "range": "± 2.32021",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 250.991,
            "range": "± 7.61848",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1.15528,
            "range": "± 15.1923",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 23.7311,
            "range": "± 5.61914",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 33.9227,
            "range": "± 6.32822",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 45.5648,
            "range": "± 9.63974",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 38.3206,
            "range": "± 10.8453",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 46.738,
            "range": "± 10.1225",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 427.399,
            "range": "± 3.66571",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 43.3897,
            "range": "± 9.71628",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 31.5267,
            "range": "± 8.84261",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 466.615,
            "range": "± 4.10597",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 40.0634,
            "range": "± 9.42461",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 64.2989,
            "range": "± 11.4972",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 357.372,
            "range": "± 13.2829",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 81.2753,
            "range": "± 9.95978",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 534.263,
            "range": "± 15.6602",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 66.5067,
            "range": "± 11.2382",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 338.378,
            "range": "± 13.3853",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.63508,
            "range": "± 5.14019",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1116.45,
            "range": "± 96226.4",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.57655,
            "range": "± 329.884",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.72153,
            "range": "± 722.036",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.51182,
            "range": "± 206.612",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.65442,
            "range": "± 593.202",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.7028,
            "range": "± 288.542",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.21549,
            "range": "± 318.243",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.192,
            "range": "± 370.677",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.98697,
            "range": "± 489.08",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.37254,
            "range": "± 219.56",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 23.2403,
            "range": "± 2.76078",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 984.185,
            "range": "± 22.5764",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 29.541,
            "range": "± 3.93055",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1314.59,
            "range": "± 38307",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 24.5323,
            "range": "± 3.00313",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 293.233,
            "range": "± 17.1881",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1103.5600000000002,
            "range": "± 109814",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1257.16,
            "range": "± 101729",
            "unit": "ns",
            "extra": "100 samples\n24 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.09603,
            "range": "± 197.329",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.09341,
            "range": "± 284.409",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.59361,
            "range": "± 849.294",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.39056,
            "range": "± 444.47",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.61448,
            "range": "± 197.673",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.2848,
            "range": "± 255.214",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.70949,
            "range": "± 161.885",
            "unit": "us",
            "extra": "100 samples\n18 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.26071,
            "range": "± 188.992",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.18359,
            "range": "± 263.837",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.51389,
            "range": "± 614.051",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 51.8275,
            "range": "± 5.58709",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.9942,
            "range": "± 1.28213",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 116.47,
            "range": "± 6.4631",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.92529,
            "range": "± 1.10076",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 105.728,
            "range": "± 6.80283",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 140.976,
            "range": "± 20.255",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.96847,
            "range": "± 150.867",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.68155,
            "range": "± 107.57",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.12341,
            "range": "± 250.419",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.8383,
            "range": "± 235.772",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 50.78,
            "range": "± 4.03493",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "54b6e2c0246ac2307a5ebb5659539eeffee8a14d",
          "message": "One set of vector operations in the SIMD plugin, and a loop vectorizer (#641)\n\nVector types and operations (`simd.vec<T,N>`, `simd.mask<N>`, `simd.*`) are\npart of NIR now, all in `plugins/simd`; the core only has the hooks that a\nplugin needs to trace, convert and lower its own operations. They replace\nthe operations per type of #640. Two front ends use them:\n\n- `val<vec<T>>`, whose interface stays. Vectors of 32 and 64 bytes are\n  vector instructions on asmjit too, and every backend gives the same bits\n  apart from the sign and payload of a NaN.\n- A loop vectorizer for counted loops over columns with filters, appends,\n  sums, lookups and gathers. The original loop stays behind it for the last\n  rows and for memory ranges that overlap. It is off by default\n  (`simd.vectorize`), and leaves loops alone that it would make slower.\n\nThe operations are lowered to AVX-512, AVX2 and NEON in asmjit, to LLVM\nvectors in mlir, and to calls or scalar code in tbc and cpp. With tiers, the\nvectorized asmjit code replaces the scalar code in the background before\nmlir is done.\n\nAlso: fixes of the inliner and the bundler for extension constants, three\npatches of AsmJit, and a compiler cache of its own for every CI leg, with\ntwo legs less.\n\n\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQvBZmNkbUjNJKqqDJP",
          "timestamp": "2026-12-25T13:25:47Z",
          "tree_id": "b52192f97bf35deb7d763dbc65682aed1eefd4d8",
          "url": "https://github.com/nebulastream/nautilus/commit/54b6e2c0246ac2307a5ebb5659539eeffee8a14d"
        },
        "date": 1798206171460,
        "tool": "catch2",
        "benches": [
          {
            "name": "completing_trace_add",
            "value": 946.851,
            "range": "± 150.3",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.33586,
            "range": "± 363.53",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.17341,
            "range": "± 810.099",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.21706,
            "range": "± 170.794",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.34047,
            "range": "± 556.503",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.35653,
            "range": "± 258.074",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.94405,
            "range": "± 208.193",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.70215,
            "range": "± 182.891",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.70744,
            "range": "± 241.145",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.11989,
            "range": "± 151.816",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 22.5816,
            "range": "± 3.25276",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 879.416,
            "range": "± 38.484",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 28.2163,
            "range": "± 3.94401",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1170.6399999999999,
            "range": "± 33463.6",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 23.0282,
            "range": "± 2.99413",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 243.447,
            "range": "± 16.255",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 954.902,
            "range": "± 116.02",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 4.57938,
            "range": "± 266.101",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.20025,
            "range": "± 84.7231",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 45.7861,
            "range": "± 4.95652",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.33688,
            "range": "± 0.469747",
            "unit": "ns",
            "extra": "100 samples\n7196 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 7.01929,
            "range": "± 826.018",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.78039,
            "range": "± 62.6325",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 1120.18,
            "range": "± 189594",
            "unit": "ns",
            "extra": "100 samples\n30 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 17.3512,
            "range": "± 1.8404",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 8.79887,
            "range": "± 1.22999",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_selectRows",
            "value": 151.706,
            "range": "± 7.35527",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_filteredSum",
            "value": 155.697,
            "range": "± 8.97685",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.57507,
            "range": "± 3.6482",
            "unit": "ns",
            "extra": "100 samples\n6892 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 6.85735,
            "range": "± 568.686",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.51048,
            "range": "± 44.0779",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 21.8241,
            "range": "± 2.31436",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 21.3397,
            "range": "± 1.66202",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 19.5615,
            "range": "± 3.16289",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_selectRows",
            "value": 162.972,
            "range": "± 9.92639",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_filteredSum",
            "value": 154.987,
            "range": "± 12.0371",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.34099,
            "range": "± 0.248148",
            "unit": "ns",
            "extra": "100 samples\n7338 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 5.06876,
            "range": "± 485.055",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.63914,
            "range": "± 214.075",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 3.47294,
            "range": "± 333.065",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 20.5777,
            "range": "± 1.143",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 13.3662,
            "range": "± 2.2868",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_selectRows",
            "value": 138.392,
            "range": "± 7.81957",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_filteredSum",
            "value": 136.635,
            "range": "± 6.05938",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 19.3352,
            "range": "± 1.26368",
            "unit": "ns",
            "extra": "100 samples\n1262 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 75.0837,
            "range": "± 3.19962",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 9.64977,
            "range": "± 75.0597",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 31.1095,
            "range": "± 2.44926",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 35.2067,
            "range": "± 2.65313",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 121.219,
            "range": "± 5.26305",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_selectRows",
            "value": 402.185,
            "range": "± 9.00949",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_filteredSum",
            "value": 425.708,
            "range": "± 10.6164",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 18.1329,
            "range": "± 1.87098",
            "unit": "ns",
            "extra": "100 samples\n1313 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 5.20215,
            "range": "± 375.417",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.49498,
            "range": "± 36.9827",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 3.50288,
            "range": "± 214.378",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 20.4153,
            "range": "± 1.10839",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 13.1479,
            "range": "± 917.6",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_selectRows",
            "value": 146.159,
            "range": "± 5.97255",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_filteredSum",
            "value": 140.517,
            "range": "± 5.60613",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_add",
            "value": 4.45474,
            "range": "± 0.550322",
            "unit": "ns",
            "extra": "100 samples\n7248 iterations"
          },
          {
            "name": "exec_mlir_vectorize_fibonacci",
            "value": 7.21951,
            "range": "± 989.269",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_vectorize_sum",
            "value": 1.82741,
            "range": "± 54.6056",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_internalCall",
            "value": 1.09243,
            "range": "± 128.289",
            "unit": "us",
            "extra": "100 samples\n30 iterations"
          },
          {
            "name": "exec_mlir_vectorize_externalCall",
            "value": 17.1417,
            "range": "± 1.80273",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_vectorize_perfComposite",
            "value": 8.52889,
            "range": "± 816.677",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_vectorize_selectRows",
            "value": 8.95571,
            "range": "± 1.17479",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_vectorize_filteredSum",
            "value": 24.7266,
            "range": "± 2.4382",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_add",
            "value": 3.42168,
            "range": "± 0.180477",
            "unit": "ns",
            "extra": "100 samples\n7226 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_fibonacci",
            "value": 5.288,
            "range": "± 752.283",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_sum",
            "value": 1.85298,
            "range": "± 60.7723",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_internalCall",
            "value": 3.48537,
            "range": "± 407.97",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_externalCall",
            "value": 20.7354,
            "range": "± 1.76922",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_perfComposite",
            "value": 12.7202,
            "range": "± 602.327",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_selectRows",
            "value": 7.53448,
            "range": "± 1.0285",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_filteredSum",
            "value": 22.7342,
            "range": "± 3.44431",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 19.663,
            "range": "± 2.01095",
            "unit": "ns",
            "extra": "100 samples\n1238 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.49572,
            "range": "± 0.659162",
            "unit": "ns",
            "extra": "100 samples\n7116 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.77471,
            "range": "± 0.57211",
            "unit": "ns",
            "extra": "100 samples\n6525 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 38.09,
            "range": "± 3.11739",
            "unit": "ns",
            "extra": "100 samples\n643 iterations"
          },
          {
            "name": "ir_add",
            "value": 1086.84,
            "range": "± 134713",
            "unit": "ns",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.82861,
            "range": "± 119.238",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.84538,
            "range": "± 180.541",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.8199,
            "range": "± 205.283",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.28616,
            "range": "± 407.236",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.27332,
            "range": "± 256.676",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.98834,
            "range": "± 184.701",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.52257,
            "range": "± 107.842",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.08779,
            "range": "± 302.201",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.22735,
            "range": "± 606.67",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.30634,
            "range": "± 443.926",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 43.0513,
            "range": "± 4.63415",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 11.0699,
            "range": "± 1.95131",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 99.7761,
            "range": "± 10.6367",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.56902,
            "range": "± 629.378",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 88.9999,
            "range": "± 6.36439",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 128.032,
            "range": "± 12.3979",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.98051,
            "range": "± 143.715",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 3.08068,
            "range": "± 173.196",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.74633,
            "range": "± 116.299",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.68394,
            "range": "± 168.026",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 7.33934,
            "range": "± 2.10132",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.69825,
            "range": "± 1.83531",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 7.30013,
            "range": "± 1.95336",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.66935,
            "range": "± 133.563",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 4.37386,
            "range": "± 805.325",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.84075,
            "range": "± 146.324",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.64127,
            "range": "± 1.38673",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 21.6127,
            "range": "± 2.51886",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.98653,
            "range": "± 1.83881",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 17.6123,
            "range": "± 2.14048",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.83134,
            "range": "± 2.1551",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 16.011,
            "range": "± 2.58481",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 23.3769,
            "range": "± 2.67839",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 19.0593,
            "range": "± 2.33696",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 20.2236,
            "range": "± 2.42876",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 19.5475,
            "range": "± 1.41794",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 21.299,
            "range": "± 2.10445",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 19.3433,
            "range": "± 2.85881",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 18.5266,
            "range": "± 2.40138",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 20.5251,
            "range": "± 1.81657",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 21.3641,
            "range": "± 1.55086",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 20.7342,
            "range": "± 1.89625",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 19.1899,
            "range": "± 2.99659",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 22.368,
            "range": "± 2.85041",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 41.7209,
            "range": "± 1.9431",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 24.4373,
            "range": "± 1.46438",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 50.9344,
            "range": "± 2.66432",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 22.0295,
            "range": "± 1.49871",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 42.054,
            "range": "± 2.3586",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 170.434,
            "range": "± 4.72045",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.1546,
            "range": "± 472.029",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.21732,
            "range": "± 369.829",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.59567,
            "range": "± 1.25919",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.15219,
            "range": "± 517.676",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.32525,
            "range": "± 386.11",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.17662,
            "range": "± 245.277",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.14315,
            "range": "± 669.251",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.13459,
            "range": "± 259.509",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.42572,
            "range": "± 404.559",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.57051,
            "range": "± 349.036",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 23.6666,
            "range": "± 2.7169",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 245.811,
            "range": "± 17.0502",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 32.6108,
            "range": "± 4.69486",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 346.561,
            "range": "± 11.2796",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 22.9974,
            "range": "± 2.14103",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 249.273,
            "range": "± 12.2705",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 0.99772,
            "range": "± 0.023386",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 16.842,
            "range": "± 4.27792",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 18.4153,
            "range": "± 5.61551",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 25.9075,
            "range": "± 7.98361",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 18.7697,
            "range": "± 4.33209",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 25.4262,
            "range": "± 5.15712",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 21.6764,
            "range": "± 5.80558",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 21.0466,
            "range": "± 4.88578",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 18.4792,
            "range": "± 4.55258",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 20.6655,
            "range": "± 5.15148",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 20.2314,
            "range": "± 4.67673",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 43.8065,
            "range": "± 8.86072",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 338.81,
            "range": "± 20.9411",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 132.268,
            "range": "± 718.597",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 500.103,
            "range": "± 23.4582",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 44.3491,
            "range": "± 11.2154",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 532.198,
            "range": "± 2.07032",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.00972,
            "range": "± 27.0146",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 4.1039,
            "range": "± 226.765",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 2.13637,
            "range": "± 144.957",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 61.9242,
            "range": "± 26.5205",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 845.731,
            "range": "± 60.2596",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 848.273,
            "range": "± 68.4079",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 20.8587,
            "range": "± 2.25546",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 13.4061,
            "range": "± 4.61502",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 79.5494,
            "range": "± 43.2133",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.73855,
            "range": "± 91.648",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.75555,
            "range": "± 87.0276",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 23.5077,
            "range": "± 2.51323",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 33.067,
            "range": "± 14.1706",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "96e54393f9250b7d335d4e9762aaeebde8ee6d34",
          "message": "Make the CI faster: -O1 for sanitizers, tests and fuzzer modes in parallel (#654)\n\nSanitizer builds use -O1, tests run in one part per core, each with its own\ntemporary directory, and the fuzzer modes run at the same time. The\ncompiler caches of the CI no longer depend on a hash of every\nCMakeLists.txt, which emptied all of them when one file changed. The debug\ninfo tests use a working directory of their own.\n\n\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\nClaude-Session: https://claude.ai/code/session_01Ae7YQvBZmNkbUjNJKqqDJP",
          "timestamp": "2026-12-25T16:09:18Z",
          "tree_id": "e4b1551788d7bca7473e112ee96c0ee04c05f9d7",
          "url": "https://github.com/nebulastream/nautilus/commit/96e54393f9250b7d335d4e9762aaeebde8ee6d34"
        },
        "date": 1798215303013,
        "tool": "catch2",
        "benches": [
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.63609,
            "range": "± 147.705",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.38387,
            "range": "± 118.201",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 1.95043,
            "range": "± 164.098",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.03783,
            "range": "± 134.412",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 1.86113,
            "range": "± 187.905",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.49272,
            "range": "± 145.216",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 4.9775,
            "range": "± 171.771",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.19699,
            "range": "± 168.131",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.13477,
            "range": "± 217.802",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 1.78421,
            "range": "± 106.398",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 2.96041,
            "range": "± 159.622",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 2.7004,
            "range": "± 140.22",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.16715,
            "range": "± 137.956",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 16.2085,
            "range": "± 223.315",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.4356,
            "range": "± 170.818",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 13.3169,
            "range": "± 166.414",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.3428,
            "range": "± 152.497",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 12.5125,
            "range": "± 204.377",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 19.9097,
            "range": "± 134.106",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 17.5651,
            "range": "± 221.592",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 17.9337,
            "range": "± 194.409",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 28.5835,
            "range": "± 30.9407",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 17.9972,
            "range": "± 423.948",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 25.6001,
            "range": "± 28.8095",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 18.0436,
            "range": "± 193.274",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 18.1315,
            "range": "± 229.797",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 17.9927,
            "range": "± 321.337",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 17.968,
            "range": "± 207.99",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 17.887,
            "range": "± 204.27",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 19.3733,
            "range": "± 347.786",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 35.4949,
            "range": "± 321.69",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 19.9624,
            "range": "± 205.55",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 42.7807,
            "range": "± 716.48",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 19.3281,
            "range": "± 214.916",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 35.5571,
            "range": "± 250.442",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 138.64,
            "range": "± 867.578",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.70675,
            "range": "± 168.818",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.49952,
            "range": "± 405.025",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 6.6188,
            "range": "± 924.99",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.48491,
            "range": "± 352.545",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.2292,
            "range": "± 515.78",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.55181,
            "range": "± 385.019",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.25908,
            "range": "± 406.295",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 4.22323,
            "range": "± 366.085",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.68915,
            "range": "± 335.531",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.94547,
            "range": "± 281.808",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 17.8952,
            "range": "± 2.56268",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 194.683,
            "range": "± 6.8025",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 22.9587,
            "range": "± 3.3708",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 271.719,
            "range": "± 9.26133",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 17.7699,
            "range": "± 2.15985",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 195.795,
            "range": "± 6.88177",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 0.909363,
            "range": "± 0.0181505",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 14.9869,
            "range": "± 5.18723",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 19.9008,
            "range": "± 5.89456",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 25.0639,
            "range": "± 5.75463",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 20.0143,
            "range": "± 5.64064",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 26.0138,
            "range": "± 6.15429",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 23.0316,
            "range": "± 5.96296",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 22.7662,
            "range": "± 6.48574",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 18.1314,
            "range": "± 5.16138",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 21.1104,
            "range": "± 6.04769",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 21.3909,
            "range": "± 5.88419",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 51.6662,
            "range": "± 12.0023",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 298.084,
            "range": "± 31.5729",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 58.4747,
            "range": "± 10.8495",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 420.277,
            "range": "± 16.656",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 45.9696,
            "range": "± 11.1148",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 284.38,
            "range": "± 13.2476",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 0.865596,
            "range": "± 0.0115213",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 798.199,
            "range": "± 77.9403",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.89647,
            "range": "± 235.253",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.08624,
            "range": "± 894.967",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.88533,
            "range": "± 201.109",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.32186,
            "range": "± 379.751",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 1.98636,
            "range": "± 209.424",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.53974,
            "range": "± 355.037",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.28692,
            "range": "± 430.824",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.18336,
            "range": "± 263.654",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.73336,
            "range": "± 183.342",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.4448,
            "range": "± 2.7673",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 835.955,
            "range": "± 83.9719",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 22.2181,
            "range": "± 2.47146",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1058.3400000000001,
            "range": "± 13785.3",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 19.0619,
            "range": "± 2.63621",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 211.802,
            "range": "± 15.2883",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 832.582,
            "range": "± 103.064",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 58.8259,
            "range": "± 21.8159",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 544.381,
            "range": "± 71.3444",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 543.203,
            "range": "± 70.4158",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 17.7003,
            "range": "± 212.654",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 14.8391,
            "range": "± 7.0167",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 119.558,
            "range": "± 112.019",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.17614,
            "range": "± 98.8798",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.17437,
            "range": "± 95.6099",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 18.8913,
            "range": "± 250.703",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 34.0926,
            "range": "± 17.6438",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 18.0034,
            "range": "± 0.940721",
            "unit": "ns",
            "extra": "100 samples\n1247 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.71962,
            "range": "± 0.0467569",
            "unit": "ns",
            "extra": "100 samples\n8946 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.05918,
            "range": "± 0.406577",
            "unit": "ns",
            "extra": "100 samples\n8129 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 32.1215,
            "range": "± 2.59222",
            "unit": "ns",
            "extra": "100 samples\n769 iterations"
          },
          {
            "name": "ir_add",
            "value": 962.593,
            "range": "± 99.8134",
            "unit": "ns",
            "extra": "100 samples\n26 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.66246,
            "range": "± 162.234",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.35297,
            "range": "± 203.671",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.6873,
            "range": "± 157.683",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.65188,
            "range": "± 266.061",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.0401,
            "range": "± 185.767",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.76814,
            "range": "± 198.607",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.28397,
            "range": "± 96.9714",
            "unit": "us",
            "extra": "100 samples\n20 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.77477,
            "range": "± 158.591",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.69427,
            "range": "± 183.187",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.38382,
            "range": "± 426.85",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 39.4988,
            "range": "± 3.13378",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.58723,
            "range": "± 1.0353",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 84.2341,
            "range": "± 5.28825",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.47242,
            "range": "± 919.7",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 74.869,
            "range": "± 4.02396",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 108.747,
            "range": "± 4.66252",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 3.81712,
            "range": "± 215.485",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.71438,
            "range": "± 207.05",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 41.8522,
            "range": "± 6.05418",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 3.26056,
            "range": "± 0.302232",
            "unit": "ns",
            "extra": "100 samples\n8929 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.00586,
            "range": "± 306.818",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 2.01381,
            "range": "± 246.681",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 803.236,
            "range": "± 35.4194",
            "unit": "ns",
            "extra": "100 samples\n37 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 16.2749,
            "range": "± 1.65327",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.57423,
            "range": "± 422.188",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_selectRows",
            "value": 104.523,
            "range": "± 2.85804",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_filteredSum",
            "value": 107.718,
            "range": "± 3.36204",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 3.18414,
            "range": "± 0.22367",
            "unit": "ns",
            "extra": "100 samples\n8127 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 4.64714,
            "range": "± 580.734",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.5756,
            "range": "± 91.9215",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 19.0574,
            "range": "± 1.79705",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 23.1971,
            "range": "± 2.40479",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 15.7125,
            "range": "± 1.14842",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_selectRows",
            "value": 111.689,
            "range": "± 6.85036",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_filteredSum",
            "value": 119.46,
            "range": "± 6.07043",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.76668,
            "range": "± 0.261942",
            "unit": "ns",
            "extra": "100 samples\n8942 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.23213,
            "range": "± 450.514",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.51524,
            "range": "± 64.2415",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 5.51273,
            "range": "± 293.412",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 22.2656,
            "range": "± 1.71684",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 9.77756,
            "range": "± 1.31965",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_selectRows",
            "value": 29.9382,
            "range": "± 9.99383",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_filteredSum",
            "value": 30.1626,
            "range": "± 9.93213",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 18.4212,
            "range": "± 1.52495",
            "unit": "ns",
            "extra": "100 samples\n1312 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 63.1004,
            "range": "± 3.92703",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 8.7146,
            "range": "± 124.936",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 31.0917,
            "range": "± 2.80659",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 34.7731,
            "range": "± 3.30001",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 100.412,
            "range": "± 5.99324",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_selectRows",
            "value": 193.894,
            "range": "± 25.3243",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_filteredSum",
            "value": 326.692,
            "range": "± 16.0923",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 19.8493,
            "range": "± 1.7648",
            "unit": "ns",
            "extra": "100 samples\n1225 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 4.31051,
            "range": "± 738.107",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.3748,
            "range": "± 153.875",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 5.57081,
            "range": "± 352.782",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 22.3072,
            "range": "± 1.87625",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 9.67332,
            "range": "± 71.725",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_selectRows",
            "value": 32.0078,
            "range": "± 6.9205",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_filteredSum",
            "value": 35.2897,
            "range": "± 11.1678",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_add",
            "value": 3.35037,
            "range": "± 0.466616",
            "unit": "ns",
            "extra": "100 samples\n8947 iterations"
          },
          {
            "name": "exec_mlir_vectorize_fibonacci",
            "value": 5.1851,
            "range": "± 878.008",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_vectorize_sum",
            "value": 2.0029,
            "range": "± 246.378",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_internalCall",
            "value": 0.811243,
            "range": "± 0.06374110000000001",
            "unit": "us",
            "extra": "100 samples\n37 iterations"
          },
          {
            "name": "exec_mlir_vectorize_externalCall",
            "value": 16.2974,
            "range": "± 1.4937",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_vectorize_perfComposite",
            "value": 6.61165,
            "range": "± 468.056",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_vectorize_selectRows",
            "value": 5.21706,
            "range": "± 686.482",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_vectorize_filteredSum",
            "value": 30.1694,
            "range": "± 2.70825",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_add",
            "value": 2.75278,
            "range": "± 0.235264",
            "unit": "ns",
            "extra": "100 samples\n8939 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_fibonacci",
            "value": 4.22685,
            "range": "± 526.891",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_sum",
            "value": 1.90899,
            "range": "± 43.4486",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_internalCall",
            "value": 5.55889,
            "range": "± 445.285",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_externalCall",
            "value": 22.6889,
            "range": "± 2.77542",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_perfComposite",
            "value": 9.84823,
            "range": "± 1.58724",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_selectRows",
            "value": 5.90845,
            "range": "± 855.344",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_filteredSum",
            "value": 25.8257,
            "range": "± 1.46263",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "c4b1dee8899ffc89dc8d75145f42ac137ef86301",
          "message": "Build only the C API, GPU and Rust parts in the CI leg that tests them (#655)",
          "timestamp": "2026-12-26T08:31:26+01:00",
          "tree_id": "4cb37b5d43bd2a6d69e609b0a93d2a47e93b3775",
          "url": "https://github.com/nebulastream/nautilus/commit/c4b1dee8899ffc89dc8d75145f42ac137ef86301"
        },
        "date": 1798270626574,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 4.03973,
            "range": "± 603.08",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 3.6384,
            "range": "± 56.6259",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 41.2725,
            "range": "± 2.40361",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 942.781,
            "range": "± 85.4692",
            "unit": "ns",
            "extra": "100 samples\n26 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.61715,
            "range": "± 145.165",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.31574,
            "range": "± 224.054",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.61148,
            "range": "± 144.777",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 2.63049,
            "range": "± 304.444",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.02729,
            "range": "± 213.101",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.73896,
            "range": "± 199.714",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.34556,
            "range": "± 99.9804",
            "unit": "us",
            "extra": "100 samples\n19 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 1.74742,
            "range": "± 157.258",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 1.68504,
            "range": "± 153.05",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 4.33746,
            "range": "± 376.657",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 36.8724,
            "range": "± 2.22706",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 8.40758,
            "range": "± 990.357",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 79.123,
            "range": "± 5.14804",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 7.1869,
            "range": "± 815.079",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 73.234,
            "range": "± 19.2387",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 111.301,
            "range": "± 6.35428",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 2.63044,
            "range": "± 136.27",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.38418,
            "range": "± 122.554",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 18.1496,
            "range": "± 1.57765",
            "unit": "ns",
            "extra": "100 samples\n1353 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 2.83296,
            "range": "± 0.436486",
            "unit": "ns",
            "extra": "100 samples\n8910 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.07168,
            "range": "± 0.447179",
            "unit": "ns",
            "extra": "100 samples\n8087 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 32.1104,
            "range": "± 2.23561",
            "unit": "ns",
            "extra": "100 samples\n758 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 3.25737,
            "range": "± 0.251425",
            "unit": "ns",
            "extra": "100 samples\n8840 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.15987,
            "range": "± 836.041",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 2.04917,
            "range": "± 260.643",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 822.483,
            "range": "± 86.6051",
            "unit": "ns",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 16.2238,
            "range": "± 1.28981",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 6.64817,
            "range": "± 628.991",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_selectRows",
            "value": 105.231,
            "range": "± 2.86488",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_filteredSum",
            "value": 107.734,
            "range": "± 3.45095",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 3.17425,
            "range": "± 0.162386",
            "unit": "ns",
            "extra": "100 samples\n8086 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 4.51298,
            "range": "± 74.5295",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.5386,
            "range": "± 121.766",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 19.0017,
            "range": "± 1.91789",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 22.8923,
            "range": "± 1.88108",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 15.894,
            "range": "± 1.63202",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_selectRows",
            "value": 112.193,
            "range": "± 6.49787",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_filteredSum",
            "value": 119.686,
            "range": "± 6.40082",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 2.76236,
            "range": "± 0.305736",
            "unit": "ns",
            "extra": "100 samples\n8755 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 4.28544,
            "range": "± 643.055",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.31077,
            "range": "± 31.6431",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 5.571,
            "range": "± 572.332",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 22.2512,
            "range": "± 1.67168",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 9.95333,
            "range": "± 1.62758",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_selectRows",
            "value": 29.8198,
            "range": "± 9.32676",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_filteredSum",
            "value": 30.2498,
            "range": "± 10.6235",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 18.1954,
            "range": "± 0.942832",
            "unit": "ns",
            "extra": "100 samples\n1294 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 63.7878,
            "range": "± 4.28801",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 8.64545,
            "range": "± 49.8606",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 31.0103,
            "range": "± 3.18461",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 34.8576,
            "range": "± 3.78555",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 100.057,
            "range": "± 5.76927",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_selectRows",
            "value": 220.572,
            "range": "± 28.0021",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_filteredSum",
            "value": 320.786,
            "range": "± 32.922",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 19.3321,
            "range": "± 2.60193",
            "unit": "ns",
            "extra": "100 samples\n1162 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 4.22187,
            "range": "± 492.198",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.27175,
            "range": "± 49.6994",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 5.62488,
            "range": "± 550.365",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 22.2049,
            "range": "± 1.84143",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 10.0704,
            "range": "± 1.58349",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_selectRows",
            "value": 34.0997,
            "range": "± 14.2952",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_filteredSum",
            "value": 29.7248,
            "range": "± 9.58531",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_add",
            "value": 3.24752,
            "range": "± 0.189705",
            "unit": "ns",
            "extra": "100 samples\n8883 iterations"
          },
          {
            "name": "exec_mlir_vectorize_fibonacci",
            "value": 5.16922,
            "range": "± 723.114",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_vectorize_sum",
            "value": 2.02729,
            "range": "± 259.673",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_internalCall",
            "value": 0.824149,
            "range": "± 0.0811366",
            "unit": "us",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_vectorize_externalCall",
            "value": 16.1033,
            "range": "± 716.967",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_vectorize_perfComposite",
            "value": 6.73597,
            "range": "± 844.239",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_vectorize_selectRows",
            "value": 5.21493,
            "range": "± 619.495",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_vectorize_filteredSum",
            "value": 30.0396,
            "range": "± 2.2883",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_add",
            "value": 2.76265,
            "range": "± 0.254552",
            "unit": "ns",
            "extra": "100 samples\n8672 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_fibonacci",
            "value": 4.28864,
            "range": "± 523.115",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_sum",
            "value": 1.87455,
            "range": "± 38.9981",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_internalCall",
            "value": 5.58355,
            "range": "± 508.01",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_externalCall",
            "value": 22.303,
            "range": "± 2.00034",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_perfComposite",
            "value": 9.68259,
            "range": "± 903.169",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_selectRows",
            "value": 4.99476,
            "range": "± 329.316",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_filteredSum",
            "value": 25.7939,
            "range": "± 1.32479",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 1.93021,
            "range": "± 133.998",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.05859,
            "range": "± 145.214",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 1.84023,
            "range": "± 115.86",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 2.51247,
            "range": "± 152.054",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 5.09306,
            "range": "± 873.084",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 3.23313,
            "range": "± 200.406",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 5.78333,
            "range": "± 5.02583",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 1.9058,
            "range": "± 251.501",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 3.61318,
            "range": "± 5.99081",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.44444,
            "range": "± 5.99304",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 3.83387,
            "range": "± 5.93247",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 17.8609,
            "range": "± 7.73429",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 3.4781,
            "range": "± 166.355",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 14.6466,
            "range": "± 7.55135",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 3.98625,
            "range": "± 6.03553",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 13.7865,
            "range": "± 7.75182",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 20.9729,
            "range": "± 6.47734",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 19.2443,
            "range": "± 7.16789",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 19.9768,
            "range": "± 8.05999",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 20.2888,
            "range": "± 6.27124",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 20.4447,
            "range": "± 10.5292",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 20.6508,
            "range": "± 11.0306",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 19.8489,
            "range": "± 5.84903",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 24.217,
            "range": "± 29.2604",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 23.2422,
            "range": "± 15.1955",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 20.7832,
            "range": "± 18.2275",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 20.7944,
            "range": "± 10.0999",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 25.2057,
            "range": "± 22.1724",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 40.1595,
            "range": "± 15.9753",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 22.8337,
            "range": "± 10.0531",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 47.3255,
            "range": "± 10.3615",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 22.0477,
            "range": "± 12.2143",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 38.7969,
            "range": "± 10.3332",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 144.138,
            "range": "± 12.748",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 1.66748,
            "range": "± 139.537",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 3.45766,
            "range": "± 378.959",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 6.39092,
            "range": "± 782.72",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 3.416,
            "range": "± 346.096",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 5.13493,
            "range": "± 572.087",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 3.54458,
            "range": "± 340.898",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 4.17517,
            "range": "± 461.525",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 6.92877,
            "range": "± 405.604",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 3.69207,
            "range": "± 381.626",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 2.94386,
            "range": "± 399.382",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 17.812,
            "range": "± 2.05612",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 198.84,
            "range": "± 14.4213",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 22.4481,
            "range": "± 2.41916",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 272.058,
            "range": "± 10.1561",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 17.5103,
            "range": "± 2.72418",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 195.694,
            "range": "± 6.33558",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 0.896054,
            "range": "± 0.0118545",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 14.6471,
            "range": "± 4.96234",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 21.394,
            "range": "± 10.5908",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 314.206,
            "range": "± 2.8669",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 19.6321,
            "range": "± 5.84976",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 28.356,
            "range": "± 10.7671",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 149.219,
            "range": "± 1.25788",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 22.3205,
            "range": "± 6.0765",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 17.9369,
            "range": "± 5.48036",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 20.9287,
            "range": "± 6.05034",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 21.3192,
            "range": "± 6.47146",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 44.9871,
            "range": "± 11.9937",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 291.378,
            "range": "± 14.317",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 58.0987,
            "range": "± 11.5614",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 428.561,
            "range": "± 23.7273",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 46.2824,
            "range": "± 11.3947",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 280.447,
            "range": "± 12.3665",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 0.8694500000000001,
            "range": "± 0.0148334",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 61.3117,
            "range": "± 23.0549",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 537.992,
            "range": "± 76.6479",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 539.836,
            "range": "± 76.9965",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 22.4112,
            "range": "± 13.6385",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 14.9196,
            "range": "± 7.30764",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 118.895,
            "range": "± 111.847",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.17108,
            "range": "± 103.539",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.17409,
            "range": "± 115.806",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 20.4204,
            "range": "± 6.90288",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 33.6365,
            "range": "± 19.0596",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 795.128,
            "range": "± 65.6245",
            "unit": "ns",
            "extra": "100 samples\n31 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 1.91894,
            "range": "± 226.535",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.09548,
            "range": "± 931.312",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 1.9274,
            "range": "± 267.378",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.40468,
            "range": "± 503.057",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.06519,
            "range": "± 334.752",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.43382,
            "range": "± 264.56",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.35811,
            "range": "± 344.014",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.30964,
            "range": "± 318.49",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 1.77709,
            "range": "± 209.985",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 18.3408,
            "range": "± 2.5395",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 846.239,
            "range": "± 46.1287",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 22.2175,
            "range": "± 2.64594",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1076.06,
            "range": "± 15383.4",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 18.5553,
            "range": "± 2.84251",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 218.85,
            "range": "± 15.5822",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 834.319,
            "range": "± 106.081",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "256b0a53d75c51120022e0934fc2edbd492ae708",
          "message": "Add main's shift tests to 0.4 and cover more shift operands (#656)\n\nCo-authored-by: Claude <noreply@anthropic.com>",
          "timestamp": "2026-12-26T08:07:08Z",
          "tree_id": "ac16d1bf69cb6dbc7b85be4862c6e4f19a4cfbf5",
          "url": "https://github.com/nebulastream/nautilus/commit/256b0a53d75c51120022e0934fc2edbd492ae708"
        },
        "date": 1798272829332,
        "tool": "catch2",
        "benches": [
          {
            "name": "tiered_twotier_addOne",
            "value": 94.9918,
            "range": "± 79.0392",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 690.116,
            "range": "± 63.0473",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 683.821,
            "range": "± 67.1146",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 23.8783,
            "range": "± 861.039",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 23.8102,
            "range": "± 6.40375",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 157.907,
            "range": "± 122.695",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.50158,
            "range": "± 119.864",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.50197,
            "range": "± 99.1603",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 25.3246,
            "range": "± 487.297",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 63.7089,
            "range": "± 23.8626",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.43935,
            "range": "± 182.082",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.70653,
            "range": "± 208.447",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.33166,
            "range": "± 192.456",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.31628,
            "range": "± 232.088",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 7.25717,
            "range": "± 403.302",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.48802,
            "range": "± 392.567",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 7.36511,
            "range": "± 399.276",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.27735,
            "range": "± 127.898",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 4.01464,
            "range": "± 320.951",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 3.73871,
            "range": "± 315.021",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.25837,
            "range": "± 243.701",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 22.4857,
            "range": "± 376.881",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.88465,
            "range": "± 424.757",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 18.5812,
            "range": "± 340.161",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.83777,
            "range": "± 370.662",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 17.5616,
            "range": "± 388.038",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 27.1716,
            "range": "± 291.226",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 23.5387,
            "range": "± 555.834",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 23.9352,
            "range": "± 987.845",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 24.7369,
            "range": "± 685.437",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 23.9555,
            "range": "± 623.339",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 24.4383,
            "range": "± 477.899",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 24.356,
            "range": "± 779.084",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 24.3887,
            "range": "± 601.314",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 23.8284,
            "range": "± 1.02632",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 24.3917,
            "range": "± 417.759",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 24.3718,
            "range": "± 1.21285",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 26.027,
            "range": "± 609.66",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 45.4811,
            "range": "± 513.075",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 26.8072,
            "range": "± 698.796",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 54.7045,
            "range": "± 660.537",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 26.0052,
            "range": "± 500.72",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 45.7925,
            "range": "± 714.386",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 180.027,
            "range": "± 3.40587",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.38704,
            "range": "± 191.793",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.82073,
            "range": "± 707.046",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 9.19906,
            "range": "± 1.3491",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.78319,
            "range": "± 435.578",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 7.18507,
            "range": "± 733.382",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.9317,
            "range": "± 487.759",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.94381,
            "range": "± 715.058",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.62933,
            "range": "± 488.127",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 5.06776,
            "range": "± 493.671",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 4.03908,
            "range": "± 430.78",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 24.1132,
            "range": "± 2.72371",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 252.475,
            "range": "± 12.8794",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 30.1983,
            "range": "± 3.37239",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 348.573,
            "range": "± 15.0704",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 24.4103,
            "range": "± 2.98734",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 252.082,
            "range": "± 11.9779",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1.14206,
            "range": "± 17.68",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 24.4508,
            "range": "± 5.46784",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 34.8769,
            "range": "± 7.93551",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 45.8242,
            "range": "± 12.0928",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 38.9741,
            "range": "± 9.36527",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 49.2411,
            "range": "± 12.8589",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 44.0475,
            "range": "± 9.01014",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 43.059,
            "range": "± 10.9679",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 29.9105,
            "range": "± 9.12561",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 41.4119,
            "range": "± 10.4322",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 40.0041,
            "range": "± 8.97189",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 65.9808,
            "range": "± 11.7898",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 375.147,
            "range": "± 61.8627",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 87.5773,
            "range": "± 15.8104",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 551.637,
            "range": "± 20.1951",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 70.0127,
            "range": "± 14.869",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 349.482,
            "range": "± 21.3675",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.14848,
            "range": "± 23.7956",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.33255,
            "range": "± 424.07",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.89573,
            "range": "± 263.101",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 57.6927,
            "range": "± 7.64326",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.26696,
            "range": "± 282.5",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.75394,
            "range": "± 125.312",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1276.4,
            "range": "± 98893.2",
            "unit": "ns",
            "extra": "100 samples\n23 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.17259,
            "range": "± 184.298",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 3.22825,
            "range": "± 350.322",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.20911,
            "range": "± 312.527",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.59368,
            "range": "± 339.362",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.73815,
            "range": "± 229.524",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.33171,
            "range": "± 192.338",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.82477,
            "range": "± 137.982",
            "unit": "us",
            "extra": "100 samples\n17 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.34793,
            "range": "± 350.673",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.25341,
            "range": "± 291.956",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.64356,
            "range": "± 515.656",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 55.6849,
            "range": "± 6.64677",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 11.0726,
            "range": "± 1.0801",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 120.262,
            "range": "± 10.0866",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 10.1039,
            "range": "± 1.22087",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 107.44,
            "range": "± 10.766",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 152.444,
            "range": "± 32.3944",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1097.42,
            "range": "± 116944",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.50636,
            "range": "± 338.678",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.51282,
            "range": "± 759.98",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.59884,
            "range": "± 287.947",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.29363,
            "range": "± 575.992",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.72099,
            "range": "± 321.218",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.35591,
            "range": "± 461.07",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.18648,
            "range": "± 409.416",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.91631,
            "range": "± 320.128",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.49735,
            "range": "± 1.61064",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 24.0922,
            "range": "± 3.0181",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 1010.11,
            "range": "± 35890.3",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 29.4771,
            "range": "± 4.7975",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1310,
            "range": "± 46622.100000000006",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 25.1427,
            "range": "± 3.18535",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 300.226,
            "range": "± 18.7889",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1107.87,
            "range": "± 122484",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.21462,
            "range": "± 0.553083",
            "unit": "ns",
            "extra": "100 samples\n8416 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 5.92842,
            "range": "± 946.568",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.92348,
            "range": "± 47.8228",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 955.324,
            "range": "± 105.938",
            "unit": "ns",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 19.4152,
            "range": "± 3.28295",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 7.8206,
            "range": "± 525.841",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_selectRows",
            "value": 125.892,
            "range": "± 4.80505",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_filteredSum",
            "value": 125.784,
            "range": "± 4.12877",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.45445,
            "range": "± 0.977085",
            "unit": "ns",
            "extra": "100 samples\n7734 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.51748,
            "range": "± 550.918",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.74671,
            "range": "± 178.141",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 23.9679,
            "range": "± 3.90262",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 27.0981,
            "range": "± 3.32517",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 19.7417,
            "range": "± 3.28593",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_selectRows",
            "value": 133.557,
            "range": "± 10.1079",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_filteredSum",
            "value": 140.817,
            "range": "± 13.1857",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.56738,
            "range": "± 0.502256",
            "unit": "ns",
            "extra": "100 samples\n8422 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 5.1139,
            "range": "± 945.496",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.62642,
            "range": "± 50.9878",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 6.38483,
            "range": "± 563.476",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 25.7769,
            "range": "± 2.59351",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 11.9198,
            "range": "± 1.76928",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_selectRows",
            "value": 108.524,
            "range": "± 6.84206",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_filteredSum",
            "value": 108.84,
            "range": "± 8.45221",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 24.0537,
            "range": "± 3.94532",
            "unit": "ns",
            "extra": "100 samples\n1297 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 78.4221,
            "range": "± 5.93035",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 10.101,
            "range": "± 184.826",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 29.1373,
            "range": "± 3.2234",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 49.2896,
            "range": "± 15.5334",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 117.272,
            "range": "± 7.83169",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_selectRows",
            "value": 221.784,
            "range": "± 32.0637",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_filteredSum",
            "value": 416.584,
            "range": "± 40.9835",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 27.1268,
            "range": "± 5.92337",
            "unit": "ns",
            "extra": "100 samples\n1269 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 4.96106,
            "range": "± 674.722",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.61652,
            "range": "± 25.0782",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 6.43837,
            "range": "± 561.589",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 25.4067,
            "range": "± 1.61634",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 11.926,
            "range": "± 1.71029",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_selectRows",
            "value": 107.417,
            "range": "± 5.3125",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_filteredSum",
            "value": 109.697,
            "range": "± 6.47778",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_add",
            "value": 4.14293,
            "range": "± 0.304163",
            "unit": "ns",
            "extra": "100 samples\n8411 iterations"
          },
          {
            "name": "exec_mlir_vectorize_fibonacci",
            "value": 5.73781,
            "range": "± 581.683",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_mlir_vectorize_sum",
            "value": 1.92124,
            "range": "± 33.1795",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_internalCall",
            "value": 0.9468390000000001,
            "range": "± 0.0742976",
            "unit": "us",
            "extra": "100 samples\n38 iterations"
          },
          {
            "name": "exec_mlir_vectorize_externalCall",
            "value": 18.9486,
            "range": "± 1.58884",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_vectorize_perfComposite",
            "value": 8.21895,
            "range": "± 1.47363",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_vectorize_selectRows",
            "value": 91.16,
            "range": "± 5.38751",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_filteredSum",
            "value": 42.166,
            "range": "± 4.72743",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_add",
            "value": 3.58265,
            "range": "± 0.650686",
            "unit": "ns",
            "extra": "100 samples\n8388 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_fibonacci",
            "value": 5.00238,
            "range": "± 794.132",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_sum",
            "value": 1.97767,
            "range": "± 19.0964",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_internalCall",
            "value": 6.49061,
            "range": "± 906.474",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_externalCall",
            "value": 25.6062,
            "range": "± 2.52084",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_perfComposite",
            "value": 12.0053,
            "range": "± 2.19771",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_selectRows",
            "value": 27.895,
            "range": "± 2.53037",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_filteredSum",
            "value": 32.2101,
            "range": "± 5.8487",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 37.3221,
            "range": "± 2.71933",
            "unit": "ns",
            "extra": "100 samples\n1357 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.4801,
            "range": "± 0.3405",
            "unit": "ns",
            "extra": "100 samples\n8360 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.89804,
            "range": "± 0.342603",
            "unit": "ns",
            "extra": "100 samples\n7744 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 39.774,
            "range": "± 3.21021",
            "unit": "ns",
            "extra": "100 samples\n707 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "c67156b1a7c0ff935c17065fb0e6ea2645c6046c",
          "message": "Test operators on two runtime operands of different types (#658)\n\nCo-authored-by: Claude <noreply@anthropic.com>",
          "timestamp": "2026-12-26T09:49:35Z",
          "tree_id": "2a010c70c1798cade094c6cb030db0314660c108",
          "url": "https://github.com/nebulastream/nautilus/commit/c67156b1a7c0ff935c17065fb0e6ea2645c6046c"
        },
        "date": 1798280042415,
        "tool": "catch2",
        "benches": [
          {
            "name": "tiered_twotier_addOne",
            "value": 75.5902,
            "range": "± 26.1702",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 706.373,
            "range": "± 81.113",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 713.418,
            "range": "± 78.9602",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.59805,
            "range": "± 175.195",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.84828,
            "range": "± 179.366",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.57783,
            "range": "± 176.89",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.77866,
            "range": "± 233.35",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 8.15232,
            "range": "± 196.34",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 5.0859,
            "range": "± 193.274",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 8.59579,
            "range": "± 239.92",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.54381,
            "range": "± 139.987",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 4.77583,
            "range": "± 301.466",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 4.25166,
            "range": "± 221.978",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.91268,
            "range": "± 271.216",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 22.3171,
            "range": "± 291.353",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 5.91284,
            "range": "± 1.41199",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 19.1568,
            "range": "± 1.29281",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 5.36984,
            "range": "± 231.391",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 17.9756,
            "range": "± 565.064",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 26.8657,
            "range": "± 1.32946",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 25.6645,
            "range": "± 328.325",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 25.9768,
            "range": "± 396.976",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 26.5484,
            "range": "± 308.644",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 25.8339,
            "range": "± 854.073",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 26.2103,
            "range": "± 349.609",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 26.4297,
            "range": "± 454.836",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 26.5986,
            "range": "± 449.985",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 26.363,
            "range": "± 629.925",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 26.1173,
            "range": "± 411.564",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 26.1239,
            "range": "± 333.093",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 27.8617,
            "range": "± 438.087",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 47.7041,
            "range": "± 392.169",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 28.3644,
            "range": "± 380.829",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 57.0199,
            "range": "± 523.881",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 27.606,
            "range": "± 339.302",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 48.0385,
            "range": "± 232.102",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 182.378,
            "range": "± 2.77505",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.22487,
            "range": "± 164.454",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.6268,
            "range": "± 475.665",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 8.49697,
            "range": "± 919.252",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.51927,
            "range": "± 527.666",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 6.68409,
            "range": "± 629.909",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 4.62563,
            "range": "± 438.085",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 5.52939,
            "range": "± 564.152",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 5.36746,
            "range": "± 445.028",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 4.8588,
            "range": "± 429.796",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 3.89011,
            "range": "± 324.681",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 22.9222,
            "range": "± 2.91696",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 252.102,
            "range": "± 9.42767",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 28.1105,
            "range": "± 2.96972",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 352.275,
            "range": "± 21.5069",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 23.183,
            "range": "± 3.70787",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 253.134,
            "range": "± 9.76737",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1.16774,
            "range": "± 12.9563",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 18.6495,
            "range": "± 5.68711",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 24.9027,
            "range": "± 6.64083",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 31.8666,
            "range": "± 7.77947",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 25.9367,
            "range": "± 7.35161",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 33.8036,
            "range": "± 7.82841",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 30.0077,
            "range": "± 7.30088",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 28.907,
            "range": "± 7.20033",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 22.7131,
            "range": "± 5.82428",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 27.4087,
            "range": "± 7.63342",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 27.8354,
            "range": "± 7.42505",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 53.7666,
            "range": "± 13.5089",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 376.869,
            "range": "± 17.1736",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 75.3358,
            "range": "± 16.7982",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 550.122,
            "range": "± 19.0444",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 57.4981,
            "range": "± 11.8427",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 364.353,
            "range": "± 17.9606",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.14578,
            "range": "± 22.9684",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 22.9338,
            "range": "± 2.5884",
            "unit": "ns",
            "extra": "100 samples\n1367 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.55812,
            "range": "± 0.323774",
            "unit": "ns",
            "extra": "100 samples\n8913 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.90258,
            "range": "± 0.382577",
            "unit": "ns",
            "extra": "100 samples\n8098 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 40.9369,
            "range": "± 2.54476",
            "unit": "ns",
            "extra": "100 samples\n761 iterations"
          },
          {
            "name": "ir_add",
            "value": 1213.36,
            "range": "± 87662.09999999999",
            "unit": "ns",
            "extra": "100 samples\n27 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 2.07423,
            "range": "± 164.898",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.99574,
            "range": "± 270.811",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_loop",
            "value": 2.09832,
            "range": "± 184.711",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.42133,
            "range": "± 296.588",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.64144,
            "range": "± 239.372",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 2.28813,
            "range": "± 219.243",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.7069,
            "range": "± 119.352",
            "unit": "us",
            "extra": "100 samples\n19 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.32887,
            "range": "± 347.863",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.1958,
            "range": "± 210.394",
            "unit": "us",
            "extra": "100 samples\n15 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.61113,
            "range": "± 458.655",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 51.7113,
            "range": "± 6.14487",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.6408,
            "range": "± 893.297",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 111.396,
            "range": "± 14.0488",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.71369,
            "range": "± 931.605",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 97.2573,
            "range": "± 7.71336",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 141.53,
            "range": "± 9.1195",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 1131.15,
            "range": "± 88071.1",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.56661,
            "range": "± 246.673",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 6.80679,
            "range": "± 817.921",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.57852,
            "range": "± 238.127",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 4.55333,
            "range": "± 506.54",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.72974,
            "range": "± 307.448",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 3.57815,
            "range": "± 600.064",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 4.41316,
            "range": "± 413.472",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.97701,
            "range": "± 279.985",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.3527,
            "range": "± 217.165",
            "unit": "us",
            "extra": "100 samples\n14 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 23.3213,
            "range": "± 2.66877",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 1064.8,
            "range": "± 52705.3",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 28.5928,
            "range": "± 3.32497",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1369.18,
            "range": "± 32666.600000000002",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 23.6945,
            "range": "± 3.18399",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 278.12,
            "range": "± 18.4861",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 1080.71,
            "range": "± 124020",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 3.24246,
            "range": "± 148.535",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 1.77059,
            "range": "± 127.321",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_chain10000",
            "value": 5.08193,
            "range": "± 341.117",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.84638,
            "range": "± 391.651",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 53.8272,
            "range": "± 4.43762",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.18159,
            "range": "± 0.359801",
            "unit": "ns",
            "extra": "100 samples\n8920 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 6.46048,
            "range": "± 380.866",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 2.19385,
            "range": "± 280.116",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 1062.1499999999999,
            "range": "± 100138",
            "unit": "ns",
            "extra": "100 samples\n37 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 21.2607,
            "range": "± 2.39294",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 8.65417,
            "range": "± 798.33",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_selectRows",
            "value": 134.694,
            "range": "± 4.23965",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_filteredSum",
            "value": 138.644,
            "range": "± 3.8388",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 4.15723,
            "range": "± 0.412749",
            "unit": "ns",
            "extra": "100 samples\n8101 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 5.9635,
            "range": "± 710.388",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 3.26399,
            "range": "± 118.08",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 25.2433,
            "range": "± 3.12347",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 30.2295,
            "range": "± 2.95591",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 20.9161,
            "range": "± 2.57089",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_selectRows",
            "value": 143.611,
            "range": "± 6.7585",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_filteredSum",
            "value": 155.511,
            "range": "± 12.6438",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.57441,
            "range": "± 0.479793",
            "unit": "ns",
            "extra": "100 samples\n8923 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 6.47607,
            "range": "± 2.06166",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 3.14957,
            "range": "± 140.427",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 7.21085,
            "range": "± 696.641",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 28.701,
            "range": "± 2.50683",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 12.7036,
            "range": "± 1.94184",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_selectRows",
            "value": 39.0075,
            "range": "± 12.2966",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_filteredSum",
            "value": 38.0762,
            "range": "± 10.7133",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 28.2967,
            "range": "± 4.53057",
            "unit": "ns",
            "extra": "100 samples\n1272 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 81.6135,
            "range": "± 5.61518",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 11.216,
            "range": "± 58.0147",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 40.5414,
            "range": "± 2.9817",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 44.7222,
            "range": "± 3.69211",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 127.612,
            "range": "± 5.30152",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_selectRows",
            "value": 247.224,
            "range": "± 29.2612",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_filteredSum",
            "value": 429.488,
            "range": "± 20.6673",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 26.5397,
            "range": "± 2.60804",
            "unit": "ns",
            "extra": "100 samples\n1286 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 5.43186,
            "range": "± 498.321",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 3.20414,
            "range": "± 158.862",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 7.24196,
            "range": "± 682.599",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 28.7402,
            "range": "± 2.19879",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 12.7551,
            "range": "± 1.67122",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_selectRows",
            "value": 38.139,
            "range": "± 11.2074",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_filteredSum",
            "value": 38.1447,
            "range": "± 11.6145",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_add",
            "value": 4.26152,
            "range": "± 0.58485",
            "unit": "ns",
            "extra": "100 samples\n8860 iterations"
          },
          {
            "name": "exec_mlir_vectorize_fibonacci",
            "value": 6.61341,
            "range": "± 958.04",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_mlir_vectorize_sum",
            "value": 2.19929,
            "range": "± 271.156",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_internalCall",
            "value": 1.06455,
            "range": "± 136.415",
            "unit": "us",
            "extra": "100 samples\n36 iterations"
          },
          {
            "name": "exec_mlir_vectorize_externalCall",
            "value": 21.187,
            "range": "± 2.40022",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_vectorize_perfComposite",
            "value": 8.6144,
            "range": "± 469.584",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_vectorize_selectRows",
            "value": 90.5835,
            "range": "± 7.89847",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_filteredSum",
            "value": 40.5204,
            "range": "± 4.44041",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_add",
            "value": 3.55466,
            "range": "± 0.309691",
            "unit": "ns",
            "extra": "100 samples\n8916 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_fibonacci",
            "value": 5.6036,
            "range": "± 727.004",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_sum",
            "value": 2.18706,
            "range": "± 188.805",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_internalCall",
            "value": 7.27275,
            "range": "± 860.661",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_externalCall",
            "value": 28.8229,
            "range": "± 2.50789",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_perfComposite",
            "value": 12.9908,
            "range": "± 2.74084",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_selectRows",
            "value": 28.4293,
            "range": "± 2.75292",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_filteredSum",
            "value": 34.2969,
            "range": "± 4.7409",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "philippgrulich@hotmail.de",
            "name": "Philipp Grulich",
            "username": "PhilippGrulich"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "d7d3885c9500f3250505dca2ae1cac7a554bae9f",
          "message": "Make LLVM's IPSCCP and SCCP fast on large loops (#661)",
          "timestamp": "2026-12-26T11:17:36+01:00",
          "tree_id": "715d46c3f0b5cff2c6c12dc691fd76af1bf558b1",
          "url": "https://github.com/nebulastream/nautilus/commit/d7d3885c9500f3250505dca2ae1cac7a554bae9f"
        },
        "date": 1798280591010,
        "tool": "catch2",
        "benches": [
          {
            "name": "pass_constantFolding_chain10000",
            "value": 4.53834,
            "range": "± 51.1491",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_compares10000",
            "value": 4.12334,
            "range": "± 40.0225",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "pass_constantFolding_noop10000",
            "value": 45.705,
            "range": "± 8.3304",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_add",
            "value": 4.28494,
            "range": "± 0.518946",
            "unit": "ns",
            "extra": "100 samples\n6965 iterations"
          },
          {
            "name": "exec_mlir_fibonacci",
            "value": 7.20104,
            "range": "± 1.31513",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_sum",
            "value": 1.76547,
            "range": "± 54.6356",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_internalCall",
            "value": 1053.74,
            "range": "± 67037.2",
            "unit": "ns",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "exec_mlir_externalCall",
            "value": 16.8385,
            "range": "± 2.03205",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_perfComposite",
            "value": 8.20675,
            "range": "± 726.164",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_selectRows",
            "value": 148.362,
            "range": "± 9.2225",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_filteredSum",
            "value": 151.651,
            "range": "± 9.37933",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_add",
            "value": 3.98805,
            "range": "± 0.688247",
            "unit": "ns",
            "extra": "100 samples\n6693 iterations"
          },
          {
            "name": "exec_cpp_fibonacci",
            "value": 6.51982,
            "range": "± 232.544",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_cpp_sum",
            "value": 2.5526,
            "range": "± 198.416",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_internalCall",
            "value": 21.0082,
            "range": "± 1.2224",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_externalCall",
            "value": 20.8391,
            "range": "± 892.156",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_perfComposite",
            "value": 18.0995,
            "range": "± 1.633",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_cpp_selectRows",
            "value": 158.436,
            "range": "± 11.5513",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_cpp_filteredSum",
            "value": 149.46,
            "range": "± 11.134",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_add",
            "value": 3.28466,
            "range": "± 0.181151",
            "unit": "ns",
            "extra": "100 samples\n7055 iterations"
          },
          {
            "name": "exec_asmjit_fibonacci",
            "value": 5.09434,
            "range": "± 831.842",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_sum",
            "value": 2.50758,
            "range": "± 140.923",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_internalCall",
            "value": 3.40139,
            "range": "± 374.411",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_externalCall",
            "value": 19.7268,
            "range": "± 745.735",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_perfComposite",
            "value": 12.9435,
            "range": "± 1.74864",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_selectRows",
            "value": 134.56,
            "range": "± 6.44887",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_filteredSum",
            "value": 132.159,
            "range": "± 5.7249",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_add",
            "value": 19.1796,
            "range": "± 1.6232",
            "unit": "ns",
            "extra": "100 samples\n1220 iterations"
          },
          {
            "name": "exec_tbc_interp_fibonacci",
            "value": 73.8836,
            "range": "± 5.38",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_sum",
            "value": 9.39423,
            "range": "± 38.3287",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_internalCall",
            "value": 30.0252,
            "range": "± 2.28081",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_externalCall",
            "value": 34.4466,
            "range": "± 4.00816",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_perfComposite",
            "value": 118.705,
            "range": "± 5.19782",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_selectRows",
            "value": 396.128,
            "range": "± 8.82612",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_interp_filteredSum",
            "value": 420.872,
            "range": "± 10.0116",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_add",
            "value": 18.4917,
            "range": "± 1.55439",
            "unit": "ns",
            "extra": "100 samples\n1273 iterations"
          },
          {
            "name": "exec_tbc_jit_fibonacci",
            "value": 5.07753,
            "range": "± 513.283",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_tbc_jit_sum",
            "value": 2.45835,
            "range": "± 16.9901",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_internalCall",
            "value": 3.36302,
            "range": "± 202.704",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_tbc_jit_externalCall",
            "value": 19.8742,
            "range": "± 1.08147",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_tbc_jit_perfComposite",
            "value": 12.8823,
            "range": "± 1.66045",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "exec_tbc_jit_selectRows",
            "value": 134.089,
            "range": "± 4.68825",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_jit_filteredSum",
            "value": 136.344,
            "range": "± 7.0378",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_add",
            "value": 4.30051,
            "range": "± 0.569033",
            "unit": "ns",
            "extra": "100 samples\n7022 iterations"
          },
          {
            "name": "exec_mlir_vectorize_fibonacci",
            "value": 6.87663,
            "range": "± 706.269",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_mlir_vectorize_sum",
            "value": 1.76884,
            "range": "± 69.3677",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_mlir_vectorize_internalCall",
            "value": 1.06786,
            "range": "± 143.031",
            "unit": "us",
            "extra": "100 samples\n29 iterations"
          },
          {
            "name": "exec_mlir_vectorize_externalCall",
            "value": 17.202,
            "range": "± 3.65723",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_mlir_vectorize_perfComposite",
            "value": 8.36191,
            "range": "± 2.06778",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_vectorize_selectRows",
            "value": 8.92777,
            "range": "± 743.9",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_mlir_vectorize_filteredSum",
            "value": 24.6168,
            "range": "± 2.12711",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_add",
            "value": 3.27935,
            "range": "± 0.141322",
            "unit": "ns",
            "extra": "100 samples\n7029 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_fibonacci",
            "value": 5.05488,
            "range": "± 453.05",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_sum",
            "value": 1.8139,
            "range": "± 64.7176",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_internalCall",
            "value": 3.44803,
            "range": "± 473.709",
            "unit": "us",
            "extra": "100 samples\n7 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_externalCall",
            "value": 20.1772,
            "range": "± 2.39083",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_perfComposite",
            "value": 12.8765,
            "range": "± 1.86683",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_selectRows",
            "value": 7.61859,
            "range": "± 1.28729",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "exec_asmjit_vectorize_filteredSum",
            "value": 22.6367,
            "range": "± 4.18078",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_add",
            "value": 832.378,
            "range": "± 57.6458",
            "unit": "ns",
            "extra": "100 samples\n28 iterations"
          },
          {
            "name": "completing_trace_ifThenElse",
            "value": 2.15195,
            "range": "± 312.307",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_deeplyNestedIfElse",
            "value": 5.78415,
            "range": "± 896.575",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "completing_trace_loop",
            "value": 2.28547,
            "range": "± 265.284",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "completing_trace_ifInsideLoop",
            "value": 3.89731,
            "range": "± 837.008",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "completing_trace_loopDirectCall",
            "value": 2.4046,
            "range": "± 156.098",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "completing_trace_pointerLoop",
            "value": 2.81695,
            "range": "± 398.531",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_staticLoop",
            "value": 3.30173,
            "range": "± 542.673",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "completing_trace_fibonacci",
            "value": 2.53159,
            "range": "± 169.697",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "completing_trace_gcd",
            "value": 2.02889,
            "range": "± 236.947",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "completing_trace_nestedIf10",
            "value": 20.789,
            "range": "± 2.19583",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_nestedIf100",
            "value": 876.674,
            "range": "± 11.7914",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10",
            "value": 26.9707,
            "range": "± 4.56307",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf100",
            "value": 1173.8,
            "range": "± 27680.9",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_chainedIf10Region",
            "value": 20.4265,
            "range": "± 2.10609",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "completing_trace_chainedIf100Region",
            "value": 253.706,
            "range": "± 18.0177",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "completing_trace_distinctSites1024",
            "value": 986.499,
            "range": "± 102.67",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "exec_tbc_addOne",
            "value": 18.8602,
            "range": "± 1.70467",
            "unit": "ns",
            "extra": "100 samples\n1219 iterations"
          },
          {
            "name": "exec_mlir_addOne",
            "value": 3.2648,
            "range": "± 0.101685",
            "unit": "ns",
            "extra": "100 samples\n6918 iterations"
          },
          {
            "name": "exec_cpp_addOne",
            "value": 3.60816,
            "range": "± 0.182947",
            "unit": "ns",
            "extra": "100 samples\n6274 iterations"
          },
          {
            "name": "exec_interpreted_addOne",
            "value": 36.5465,
            "range": "± 2.52785",
            "unit": "ns",
            "extra": "100 samples\n628 iterations"
          },
          {
            "name": "tiered_twotier_addOne",
            "value": 53.9686,
            "range": "± 16.901",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_addOne",
            "value": 852.638,
            "range": "± 60.4077",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_addOne",
            "value": 854.269,
            "range": "± 62.5096",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_addOne",
            "value": 19.5662,
            "range": "± 2.51851",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_addOne",
            "value": 13.377,
            "range": "± 5.69666",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "tiered_twotier_sumLoop",
            "value": 75.8037,
            "range": "± 21.2503",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "tiered_singletier_sumLoop",
            "value": 1.74618,
            "range": "± 95.8155",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_mlir_sumLoop",
            "value": 1.75817,
            "range": "± 90.6037",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_cpp_sumLoop",
            "value": 21.5599,
            "range": "± 2.47001",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "single_compile_tbc_sumLoop",
            "value": 31.3391,
            "range": "± 16.4041",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_tiered_tbc_to_mlir",
            "value": 4.06027,
            "range": "± 2.21766",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "e2e_single_mlir",
            "value": 2.36078,
            "range": "± 2.17371",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_add",
            "value": 1081.3600000000001,
            "range": "± 72986.59999999999",
            "unit": "ns",
            "extra": "100 samples\n22 iterations"
          },
          {
            "name": "ir_ifThenElse",
            "value": 1.85017,
            "range": "± 215.669",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_deeplyNestedIfElse",
            "value": 2.75452,
            "range": "± 173.467",
            "unit": "us",
            "extra": "100 samples\n9 iterations"
          },
          {
            "name": "ir_loop",
            "value": 1.86382,
            "range": "± 250.225",
            "unit": "us",
            "extra": "100 samples\n13 iterations"
          },
          {
            "name": "ir_ifInsideLoop",
            "value": 3.1292,
            "range": "± 430.804",
            "unit": "us",
            "extra": "100 samples\n8 iterations"
          },
          {
            "name": "ir_loopDirectCall",
            "value": 2.3401,
            "range": "± 156.027",
            "unit": "us",
            "extra": "100 samples\n11 iterations"
          },
          {
            "name": "ir_pointerLoop",
            "value": 1.95778,
            "range": "± 109.266",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_staticLoop",
            "value": 1.57344,
            "range": "± 283.203",
            "unit": "us",
            "extra": "100 samples\n16 iterations"
          },
          {
            "name": "ir_fibonacci",
            "value": 2.00614,
            "range": "± 126.726",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_gcd",
            "value": 2.1996,
            "range": "± 552.32",
            "unit": "us",
            "extra": "100 samples\n12 iterations"
          },
          {
            "name": "ir_nestedIf10",
            "value": 5.36959,
            "range": "± 685.66",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "ir_nestedIf100",
            "value": 43.1786,
            "range": "± 5.17889",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10",
            "value": 10.8009,
            "range": "± 1.66179",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100",
            "value": 102.526,
            "range": "± 6.51589",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_chainedIf10Region",
            "value": 9.74833,
            "range": "± 1.15206",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "ir_chainedIf100Region",
            "value": 92.3968,
            "range": "± 7.26696",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "ir_distinctSites1024",
            "value": 124.22,
            "range": "± 14.8886",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_add",
            "value": 2.7988,
            "range": "± 128.728",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifThenElse",
            "value": 2.98211,
            "range": "± 133.044",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_deeplyNestedIfElse",
            "value": 2.67134,
            "range": "± 108.061",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loop",
            "value": 3.56406,
            "range": "± 146.527",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_ifInsideLoop",
            "value": 6.69171,
            "range": "± 247.237",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_loopDirectCall",
            "value": 4.4477,
            "range": "± 159.205",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_pointerLoop",
            "value": 7.1599,
            "range": "± 1.76546",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_staticLoop",
            "value": 2.85515,
            "range": "± 2.22819",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_fibonacci",
            "value": 4.38072,
            "range": "± 2.28361",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_gcd",
            "value": 4.02949,
            "range": "± 1.95472",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf10",
            "value": 4.52539,
            "range": "± 1.86914",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_nestedIf100",
            "value": 20.877,
            "range": "± 648.683",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10",
            "value": 4.90084,
            "range": "± 2.07166",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100",
            "value": 17.1926,
            "range": "± 2.65234",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf10Region",
            "value": 4.62553,
            "range": "± 164.252",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_chainedIf100Region",
            "value": 16.0195,
            "range": "± 1.95685",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_mlir_distinctSites1024",
            "value": 22.9683,
            "range": "± 1.21187",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_add",
            "value": 19.3088,
            "range": "± 2.27254",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifThenElse",
            "value": 19.8969,
            "range": "± 2.78031",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_deeplyNestedIfElse",
            "value": 20.1593,
            "range": "± 2.07319",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loop",
            "value": 19.4876,
            "range": "± 1.27403",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_ifInsideLoop",
            "value": 19.9952,
            "range": "± 1.13264",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_loopDirectCall",
            "value": 19.952,
            "range": "± 2.81766",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_pointerLoop",
            "value": 20.3142,
            "range": "± 1.81502",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_staticLoop",
            "value": 19.4516,
            "range": "± 2.0241",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_fibonacci",
            "value": 19.7891,
            "range": "± 1.66885",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_gcd",
            "value": 19.9294,
            "range": "± 2.61912",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf10",
            "value": 21.8369,
            "range": "± 2.53403",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_nestedIf100",
            "value": 41.353,
            "range": "± 2.77016",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10",
            "value": 23.085,
            "range": "± 2.48263",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100",
            "value": 49.4233,
            "range": "± 2.01979",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf10Region",
            "value": 22.0848,
            "range": "± 2.33776",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_chainedIf100Region",
            "value": 41.2534,
            "range": "± 2.38293",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_cpp_distinctSites1024",
            "value": 165.659,
            "range": "± 3.08064",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_add",
            "value": 2.35012,
            "range": "± 204.075",
            "unit": "us",
            "extra": "100 samples\n10 iterations"
          },
          {
            "name": "comp_tbc_ifThenElse",
            "value": 4.81202,
            "range": "± 404.197",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_deeplyNestedIfElse",
            "value": 9.01037,
            "range": "± 952.838",
            "unit": "us",
            "extra": "100 samples\n3 iterations"
          },
          {
            "name": "comp_tbc_loop",
            "value": 4.89545,
            "range": "± 1.01061",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_ifInsideLoop",
            "value": 7.20779,
            "range": "± 1.28767",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_loopDirectCall",
            "value": 5.15796,
            "range": "± 450.146",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_pointerLoop",
            "value": 6.29812,
            "range": "± 1.38386",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_staticLoop",
            "value": 6.3483,
            "range": "± 559.078",
            "unit": "us",
            "extra": "100 samples\n4 iterations"
          },
          {
            "name": "comp_tbc_fibonacci",
            "value": 5.14924,
            "range": "± 461.104",
            "unit": "us",
            "extra": "100 samples\n5 iterations"
          },
          {
            "name": "comp_tbc_gcd",
            "value": 4.15113,
            "range": "± 557.029",
            "unit": "us",
            "extra": "100 samples\n6 iterations"
          },
          {
            "name": "comp_tbc_nestedIf10",
            "value": 26.9289,
            "range": "± 4.80743",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_nestedIf100",
            "value": 258.485,
            "range": "± 8.10452",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10",
            "value": 34.2663,
            "range": "± 5.36308",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100",
            "value": 366.803,
            "range": "± 11.1108",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf10Region",
            "value": 26.6651,
            "range": "± 3.8547",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_chainedIf100Region",
            "value": 266.022,
            "range": "± 17.3203",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_tbc_distinctSites1024",
            "value": 1.0695,
            "range": "± 24.5872",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_add",
            "value": 14.6594,
            "range": "± 5.90232",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_ifThenElse",
            "value": 18.2233,
            "range": "± 4.36779",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_deeplyNestedIfElse",
            "value": 25.577,
            "range": "± 8.70313",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loop",
            "value": 19.7741,
            "range": "± 9.32224",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_ifInsideLoop",
            "value": 26.9122,
            "range": "± 13.2477",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_loopDirectCall",
            "value": 22.1565,
            "range": "± 5.09269",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_pointerLoop",
            "value": 22.1606,
            "range": "± 7.47021",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_staticLoop",
            "value": 19.2516,
            "range": "± 2.92192",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_fibonacci",
            "value": 20.8428,
            "range": "± 4.16877",
            "unit": "us",
            "extra": "100 samples\n2 iterations"
          },
          {
            "name": "comp_asmjit_gcd",
            "value": 21.622,
            "range": "± 8.28632",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf10",
            "value": 44.3425,
            "range": "± 8.97717",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_nestedIf100",
            "value": 335.611,
            "range": "± 16.8358",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10",
            "value": 59.7064,
            "range": "± 9.91911",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100",
            "value": 713.491,
            "range": "± 1.9954",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf10Region",
            "value": 45.4124,
            "range": "± 11.5356",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_chainedIf100Region",
            "value": 322.261,
            "range": "± 18.1947",
            "unit": "us",
            "extra": "100 samples\n1 iterations"
          },
          {
            "name": "comp_asmjit_distinctSites1024",
            "value": 1.04973,
            "range": "± 27.6085",
            "unit": "ms",
            "extra": "100 samples\n1 iterations"
          }
        ]
      }
    ]
  }
}