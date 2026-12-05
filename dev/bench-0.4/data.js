window.BENCHMARK_DATA = {
  "lastUpdate": 1796484538914,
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
      }
    ]
  }
}