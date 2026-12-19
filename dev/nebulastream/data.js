window.BENCHMARK_DATA = {
  "lastUpdate": 1797651328714,
  "repoUrl": "https://github.com/nebulastream/nautilus",
  "entries": {
    "NebulaStream Systests": [
      {
        "commit": {
          "author": {
            "name": "Philipp Grulich",
            "username": "PhilippGrulich",
            "email": "philippgrulich@hotmail.de"
          },
          "committer": {
            "name": "GitHub",
            "username": "web-flow",
            "email": "noreply@github.com"
          },
          "id": "bf1d5febed3639fbbd19c879fc1e94e85c21c662",
          "message": "NebulaStream job: record benchmarks on manual runs; run nightly when NebulaStream main changed too (#555)",
          "timestamp": "2026-10-13T09:51:24Z",
          "url": "https://github.com/nebulastream/nautilus/commit/bf1d5febed3639fbbd19c879fc1e94e85c21c662"
        },
        "date": 1791888799636,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "mlir query nexmark scan: compilation",
            "value": 107.969,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=4.11 ssaCreation=1.4 irGeneration=1.17 irPasses.noThrowInference=0.0111 irPasses.exceptionRegionPreparation=0.106 mlir.loweringFromIR=7.44 mlir.pipeline=16.5 llvm.optimizerBuild=0.00548 jit.compile=75 backend=0.894 other=1.18"
          },
          {
            "name": "mlir query nexmark scan: execution",
            "value": 3.359,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q1 map: compilation",
            "value": 69.982,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.42 ssaCreation=0.395 irGeneration=0.405 irPasses.noThrowInference=0.00521 irPasses.exceptionRegionPreparation=0.0487 mlir.loweringFromIR=2.81 mlir.pipeline=9.17 llvm.optimizerBuild=0.01 jit.compile=53.1 backend=1.73 other=0.94"
          },
          {
            "name": "mlir query nexmark q1 map: execution",
            "value": 2.59,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q2 filter: compilation",
            "value": 113.292,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=5.2 ssaCreation=1.69 irGeneration=1.25 irPasses.noThrowInference=0.0131 irPasses.exceptionRegionPreparation=0.113 mlir.loweringFromIR=8.15 mlir.pipeline=18.1 llvm.optimizerBuild=0.00548 jit.compile=76.7 backend=0.873 other=1.19"
          },
          {
            "name": "mlir query nexmark q2 filter: execution",
            "value": 1.787,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 901,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=25.9 ssaCreation=8.65 irGeneration=7.23 irPasses.noThrowInference=0.0762 irPasses.exceptionRegionPreparation=0.882 mlir.loweringFromIR=45.5 mlir.pipeline=146 llvm.optimizerBuild=0.0694 jit.compile=647 backend=8.6 other=10.6"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: execution",
            "value": 12.991,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: compilation",
            "value": 2317.03,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=107 ssaCreation=55.4 irGeneration=36.2 irPasses.noThrowInference=0.248 irPasses.exceptionRegionPreparation=4.55 mlir.loweringFromIR=236 mlir.pipeline=680 llvm.optimizerBuild=0.0255 jit.compile=1.15e+03 backend=3.59 other=47.6"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: execution",
            "value": 13.671,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1970.777,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=92.3 ssaCreation=47.7 irGeneration=30.5 irPasses.noThrowInference=0.222 irPasses.exceptionRegionPreparation=4.1 mlir.loweringFromIR=188 mlir.pipeline=543 llvm.optimizerBuild=0.0242 jit.compile=1.02e+03 backend=3.04 other=34.7"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: execution",
            "value": 5.671,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb filter group sum: compilation",
            "value": 184.466,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=10.2 ssaCreation=1.76 irGeneration=1.5 irPasses.noThrowInference=0.0136 irPasses.exceptionRegionPreparation=0.0866 mlir.loweringFromIR=8.39 mlir.pipeline=23.4 llvm.optimizerBuild=0.0112 jit.compile=136 backend=1.67 other=1.72"
          },
          {
            "name": "mlir query ysb filter group sum: execution",
            "value": 1.704,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb varsized filter group count: compilation",
            "value": 189.967,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=10.8 ssaCreation=2.27 irGeneration=1.75 irPasses.noThrowInference=0.0138 irPasses.exceptionRegionPreparation=0.0927 mlir.loweringFromIR=9.13 mlir.pipeline=25.7 llvm.optimizerBuild=0.0117 jit.compile=137 backend=1.69 other=1.86"
          },
          {
            "name": "mlir query ysb varsized filter group count: execution",
            "value": 1.177,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group avg: compilation",
            "value": 196.247,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds\npasses tracing=7.06 ssaCreation=2.63 irGeneration=1.81 irPasses.noThrowInference=0.0185 irPasses.exceptionRegionPreparation=0.166 mlir.loweringFromIR=11.6 mlir.pipeline=30.7 llvm.optimizerBuild=0.0168 jit.compile=137 backend=2.18 other=2.29"
          },
          {
            "name": "mlir query lrb sliding group avg: execution",
            "value": 62.665,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group count: compilation",
            "value": 186.915,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds\npasses tracing=6.05 ssaCreation=1.81 irGeneration=1.46 irPasses.noThrowInference=0.015 irPasses.exceptionRegionPreparation=0.121 mlir.loweringFromIR=8.77 mlir.pipeline=24.7 llvm.optimizerBuild=0.0155 jit.compile=140 backend=2.22 other=1.85"
          },
          {
            "name": "mlir query lrb sliding group count: execution",
            "value": 39.434,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: compilation",
            "value": 188.06,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=11 ssaCreation=1.76 irGeneration=1.48 irPasses.noThrowInference=0.0132 irPasses.exceptionRegionPreparation=0.0915 mlir.loweringFromIR=8.54 mlir.pipeline=23.7 llvm.optimizerBuild=0.0102 jit.compile=138 backend=1.67 other=1.77"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: execution",
            "value": 4.302,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: compilation",
            "value": 270.733,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=14.2 ssaCreation=3.22 irGeneration=2.37 irPasses.noThrowInference=0.0254 irPasses.exceptionRegionPreparation=0.154 mlir.loweringFromIR=14.9 mlir.pipeline=39.1 llvm.optimizerBuild=0.0123 jit.compile=192 backend=1.57 other=2.65"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: execution",
            "value": 3.014,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs range filter: compilation",
            "value": 113.899,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=5.07 ssaCreation=1.71 irGeneration=1.26 irPasses.noThrowInference=0.00988 irPasses.exceptionRegionPreparation=0.0986 mlir.loweringFromIR=7.81 mlir.pipeline=18 llvm.optimizerBuild=0.00572 jit.compile=77.7 backend=0.892 other=1.2"
          },
          {
            "name": "mlir query debs range filter: execution",
            "value": 1.924,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs union: compilation",
            "value": 150.839,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds\npasses tracing=4.09 ssaCreation=1.01 irGeneration=1.02 irPasses.noThrowInference=0.0127 irPasses.exceptionRegionPreparation=0.0865 mlir.loweringFromIR=6.52 mlir.pipeline=20 llvm.optimizerBuild=0.0207 jit.compile=113 backend=2.99 other=1.98"
          },
          {
            "name": "mlir query debs union: execution",
            "value": 6.04,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir query wide arithmetic expression: compilation",
            "value": 62.164,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.32 ssaCreation=0.598 irGeneration=0.548 irPasses.noThrowInference=0.00604 irPasses.exceptionRegionPreparation=0.0494 mlir.loweringFromIR=3.5 mlir.pipeline=8.04 jit.compile=45.3 backend=1.01 other=0.592"
          },
          {
            "name": "mlir query wide arithmetic expression: execution",
            "value": 0.569,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested maps: compilation",
            "value": 92.059,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds\npasses tracing=1.82 ssaCreation=0.566 irGeneration=0.572 irPasses.noThrowInference=0.00706 irPasses.exceptionRegionPreparation=0.0778 mlir.loweringFromIR=3.77 mlir.pipeline=10.9 llvm.optimizerBuild=0.0151 jit.compile=70.5 backend=2.35 other=1.31"
          },
          {
            "name": "mlir query nested maps: execution",
            "value": 0.699,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query round all integer widths: compilation",
            "value": 125.185,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=8.26 ssaCreation=1.53 irGeneration=1.34 irPasses.noThrowInference=0.0147 irPasses.exceptionRegionPreparation=0.123 mlir.loweringFromIR=8.65 mlir.pipeline=17.1 llvm.optimizerBuild=0.00544 jit.compile=86.2 backend=0.895 other=1.15"
          },
          {
            "name": "mlir query round all integer widths: execution",
            "value": 0.678,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query string concat: compilation",
            "value": 85.564,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=1.89 ssaCreation=0.617 irGeneration=0.586 irPasses.noThrowInference=0.00715 irPasses.exceptionRegionPreparation=0.0765 mlir.loweringFromIR=3.9 mlir.pipeline=11.2 llvm.optimizerBuild=0.00996 jit.compile=64.4 backend=1.69 other=1.05"
          },
          {
            "name": "mlir query string concat: execution",
            "value": 0.626,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query filter on string concat: compilation",
            "value": 77.083,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.54 ssaCreation=1.1 irGeneration=0.932 irPasses.noThrowInference=0.00818 irPasses.exceptionRegionPreparation=0.053 mlir.loweringFromIR=5.6 mlir.pipeline=11 jit.compile=53 backend=0.935 other=0.758"
          },
          {
            "name": "mlir query filter on string concat: execution",
            "value": 0.534,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query varsized in list filter: compilation",
            "value": 71.273,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.75 ssaCreation=0.921 irGeneration=0.795 irPasses.noThrowInference=0.00869 irPasses.exceptionRegionPreparation=0.0569 mlir.loweringFromIR=4.75 mlir.pipeline=9.6 llvm.optimizerBuild=0.00505 jit.compile=50.4 backend=0.965 other=0.676"
          },
          {
            "name": "mlir query varsized in list filter: execution",
            "value": 0.559,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested json scan: compilation",
            "value": 69.468,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.93 ssaCreation=0.701 irGeneration=0.649 irPasses.noThrowInference=0.00694 irPasses.exceptionRegionPreparation=0.0562 mlir.loweringFromIR=4.16 mlir.pipeline=8.7 jit.compile=51.7 backend=1.03 other=0.628"
          },
          {
            "name": "mlir query nested json scan: execution",
            "value": 0.603,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query widest schema scan: compilation",
            "value": 23177.85,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.65e+04 ssaCreation=387 irGeneration=196 irPasses.noThrowInference=0.547 irPasses.exceptionRegionPreparation=3.23 mlir.loweringFromIR=1.26e+03 mlir.pipeline=756 llvm.optimizerBuild=0.00955 jit.compile=3.81e+03 backend=6.38 other=292"
          },
          {
            "name": "mlir query widest schema scan: execution",
            "value": 1.109,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "mlir query tumbling all aggregates: compilation",
            "value": 281.774,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=9.66 ssaCreation=3.68 irGeneration=2.56 irPasses.noThrowInference=0.0226 irPasses.exceptionRegionPreparation=0.182 mlir.loweringFromIR=15.5 mlir.pipeline=39.9 llvm.optimizerBuild=0.0115 jit.compile=205 backend=1.49 other=2.7"
          },
          {
            "name": "mlir query tumbling all aggregates: execution",
            "value": 0.967,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling median of expression: compilation",
            "value": 217.268,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds\npasses tracing=4.49 ssaCreation=2.71 irGeneration=1.77 irPasses.noThrowInference=0.0171 irPasses.exceptionRegionPreparation=0.156 mlir.loweringFromIR=11.6 mlir.pipeline=30.3 llvm.optimizerBuild=0.0166 jit.compile=161 backend=2.12 other=2.3"
          },
          {
            "name": "mlir query tumbling median of expression: execution",
            "value": 1.079,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding group count: compilation",
            "value": 158.833,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=6.13 ssaCreation=1.58 irGeneration=1.32 irPasses.noThrowInference=0.0118 irPasses.exceptionRegionPreparation=0.0642 mlir.loweringFromIR=7.21 mlir.pipeline=18.9 llvm.optimizerBuild=0.01 jit.compile=120 backend=1.71 other=1.38"
          },
          {
            "name": "mlir query sliding group count: execution",
            "value": 0.849,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query aggregation of union: compilation",
            "value": 183.003,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds\npasses tracing=3.22 ssaCreation=1.15 irGeneration=1.07 irPasses.noThrowInference=0.0135 irPasses.exceptionRegionPreparation=0.114 mlir.loweringFromIR=6.51 mlir.pipeline=21.8 llvm.optimizerBuild=0.0258 jit.compile=143 backend=3.7 other=2.45"
          },
          {
            "name": "mlir query aggregation of union: execution",
            "value": 1.161,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling left outer join: compilation",
            "value": 1407.207,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=49.6 ssaCreation=23.4 irGeneration=16.1 irPasses.noThrowInference=0.13 irPasses.exceptionRegionPreparation=2.03 mlir.loweringFromIR=104 mlir.pipeline=281 llvm.optimizerBuild=0.0218 jit.compile=905 backend=2.76 other=15.8"
          },
          {
            "name": "mlir query tumbling left outer join: execution",
            "value": 26.034,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling full outer join: compilation",
            "value": 1406.586,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=49.9 ssaCreation=23.5 irGeneration=16 irPasses.noThrowInference=0.139 irPasses.exceptionRegionPreparation=2.09 mlir.loweringFromIR=102 mlir.pipeline=284 llvm.optimizerBuild=0.0217 jit.compile=909 backend=2.79 other=16.5"
          },
          {
            "name": "mlir query tumbling full outer join: execution",
            "value": 29.267,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding right outer join: compilation",
            "value": 1406.615,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=49.8 ssaCreation=23.3 irGeneration=15.9 irPasses.noThrowInference=0.126 irPasses.exceptionRegionPreparation=2.01 mlir.loweringFromIR=103 mlir.pipeline=284 llvm.optimizerBuild=0.0214 jit.compile=910 backend=2.79 other=15.9"
          },
          {
            "name": "mlir query sliding right outer join: execution",
            "value": 1.553,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding inner join: compilation",
            "value": 752.358,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds\npasses tracing=27.7 ssaCreation=7.99 irGeneration=6.5 irPasses.noThrowInference=0.0659 irPasses.exceptionRegionPreparation=0.944 mlir.loweringFromIR=43.8 mlir.pipeline=143 llvm.optimizerBuild=0.0256 jit.compile=510 backend=3.39 other=7.57"
          },
          {
            "name": "mlir query sliding inner join: execution",
            "value": 1.139,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested join quoted identifiers: compilation",
            "value": 764.204,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds\npasses tracing=26.9 ssaCreation=8.26 irGeneration=6.63 irPasses.noThrowInference=0.0727 irPasses.exceptionRegionPreparation=0.904 mlir.loweringFromIR=43.8 mlir.pipeline=145 llvm.optimizerBuild=0.0309 jit.compile=521 backend=4.01 other=7.93"
          },
          {
            "name": "mlir query nested join quoted identifiers: execution",
            "value": 1.329,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds"
          },
          {
            "name": "mlir query medical cast filter: compilation",
            "value": 274.731,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=16.9 ssaCreation=4.56 irGeneration=3.59 irPasses.noThrowInference=0.0236 irPasses.exceptionRegionPreparation=0.195 mlir.loweringFromIR=18 mlir.pipeline=44.7 llvm.optimizerBuild=0.0136 jit.compile=182 backend=1.57 other=3.23"
          },
          {
            "name": "mlir query medical cast filter: execution",
            "value": 0.972,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark scan: compilation",
            "value": 12.812,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=4.19 ssaCreation=1.38 irGeneration=1.18 irPasses.noThrowInference=0.011 irPasses.exceptionRegionPreparation=0.106 asmjit.compile=5.7 backend=0.057 other=0.203"
          },
          {
            "name": "asmjit query nexmark scan: execution",
            "value": 3.64,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q1 map: compilation",
            "value": 5.113,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.44 ssaCreation=0.37 irGeneration=0.496 irPasses.noThrowInference=0.00614 irPasses.exceptionRegionPreparation=0.0554 asmjit.compile=2.51 backend=0.0547 other=0.193"
          },
          {
            "name": "asmjit query nexmark q1 map: execution",
            "value": 2.541,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q2 filter: compilation",
            "value": 14.725,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=5.14 ssaCreation=1.68 irGeneration=1.26 irPasses.noThrowInference=0.0143 irPasses.exceptionRegionPreparation=0.114 asmjit.compile=6.19 backend=0.058 other=0.228"
          },
          {
            "name": "asmjit query nexmark q2 filter: execution",
            "value": 1.801,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: compilation",
            "value": 81.636,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=26.8 ssaCreation=9.33 irGeneration=7.67 irPasses.noThrowInference=0.0718 irPasses.exceptionRegionPreparation=1.03 asmjit.compile=34.9 backend=0.0721 other=1.75"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: execution",
            "value": 14.044,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: compilation",
            "value": 486.241,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=107 ssaCreation=58.5 irGeneration=36.5 irPasses.noThrowInference=0.241 irPasses.exceptionRegionPreparation=4.59 asmjit.compile=272 backend=0.0692 other=5.68"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: execution",
            "value": 14.476,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: compilation",
            "value": 399.342,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=91.5 ssaCreation=48.8 irGeneration=30.6 irPasses.noThrowInference=0.216 irPasses.exceptionRegionPreparation=4.13 asmjit.compile=220 backend=0.0677 other=5.26"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: execution",
            "value": 5.856,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb filter group sum: compilation",
            "value": 20.831,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=10.1 ssaCreation=1.87 irGeneration=1.66 irPasses.noThrowInference=0.0138 irPasses.exceptionRegionPreparation=0.0909 asmjit.compile=6.53 backend=0.0569 other=0.418"
          },
          {
            "name": "asmjit query ysb filter group sum: execution",
            "value": 1.744,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb varsized filter group count: compilation",
            "value": 22.747,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=10.8 ssaCreation=2.46 irGeneration=1.84 irPasses.noThrowInference=0.0199 irPasses.exceptionRegionPreparation=0.0958 asmjit.compile=6.91 backend=0.0557 other=0.425"
          },
          {
            "name": "asmjit query ysb varsized filter group count: execution",
            "value": 1.161,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group avg: compilation",
            "value": 20.588,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds\npasses tracing=6.88 ssaCreation=2.59 irGeneration=1.84 irPasses.noThrowInference=0.0178 irPasses.exceptionRegionPreparation=0.16 asmjit.compile=8.37 backend=0.0599 other=0.411"
          },
          {
            "name": "asmjit query lrb sliding group avg: execution",
            "value": 74.103,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group count: compilation",
            "value": 16.301,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds\npasses tracing=6.03 ssaCreation=1.8 irGeneration=1.47 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.127 asmjit.compile=6.4 backend=0.0576 other=0.378"
          },
          {
            "name": "asmjit query lrb sliding group count: execution",
            "value": 47.667,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: compilation",
            "value": 21.877,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=10.8 ssaCreation=1.89 irGeneration=1.65 irPasses.noThrowInference=0.0142 irPasses.exceptionRegionPreparation=0.0929 asmjit.compile=6.93 backend=0.0568 other=0.411"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: execution",
            "value": 4.691,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: compilation",
            "value": 33.505,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=14.1 ssaCreation=3.36 irGeneration=2.51 irPasses.noThrowInference=0.0251 irPasses.exceptionRegionPreparation=0.16 asmjit.compile=12.5 backend=0.0552 other=0.628"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: execution",
            "value": 3.286,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs range filter: compilation",
            "value": 14.634,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=5.12 ssaCreation=1.75 irGeneration=1.27 irPasses.noThrowInference=0.0111 irPasses.exceptionRegionPreparation=0.101 asmjit.compile=6.12 backend=0.056 other=0.208"
          },
          {
            "name": "asmjit query debs range filter: execution",
            "value": 1.933,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs union: compilation",
            "value": 11.795,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds\npasses tracing=4.03 ssaCreation=1.03 irGeneration=1.02 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0852 asmjit.compile=5.23 backend=0.059 other=0.382"
          },
          {
            "name": "asmjit query debs union: execution",
            "value": 6.445,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query wide arithmetic expression: compilation",
            "value": 6.501,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.31 ssaCreation=0.602 irGeneration=0.529 irPasses.noThrowInference=0.00582 irPasses.exceptionRegionPreparation=0.0543 asmjit.compile=2.75 backend=0.0507 other=0.147"
          },
          {
            "name": "asmjit query wide arithmetic expression: execution",
            "value": 0.417,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested maps: compilation",
            "value": 6.547,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds\npasses tracing=1.84 ssaCreation=0.559 irGeneration=0.613 irPasses.noThrowInference=0.00711 irPasses.exceptionRegionPreparation=0.0762 asmjit.compile=3.08 backend=0.0561 other=0.287"
          },
          {
            "name": "asmjit query nested maps: execution",
            "value": 0.419,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query round all integer widths: compilation",
            "value": 18.336,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=8.21 ssaCreation=1.51 irGeneration=1.33 irPasses.noThrowInference=0.0148 irPasses.exceptionRegionPreparation=0.122 asmjit.compile=6.93 backend=0.0528 other=0.23"
          },
          {
            "name": "asmjit query round all integer widths: execution",
            "value": 0.546,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query string concat: compilation",
            "value": 6.738,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=2.01 ssaCreation=0.625 irGeneration=0.58 irPasses.noThrowInference=0.00729 irPasses.exceptionRegionPreparation=0.0785 asmjit.compile=3.17 backend=0.0534 other=0.216"
          },
          {
            "name": "asmjit query string concat: execution",
            "value": 0.412,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query filter on string concat: compilation",
            "value": 10.098,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.57 ssaCreation=1.13 irGeneration=0.945 irPasses.noThrowInference=0.00908 irPasses.exceptionRegionPreparation=0.0495 asmjit.compile=4.15 backend=0.0499 other=0.185"
          },
          {
            "name": "asmjit query filter on string concat: execution",
            "value": 0.431,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query varsized in list filter: compilation",
            "value": 8.246,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.74 ssaCreation=0.899 irGeneration=0.768 irPasses.noThrowInference=0.0078 irPasses.exceptionRegionPreparation=0.0559 asmjit.compile=3.54 backend=0.0566 other=0.184"
          },
          {
            "name": "asmjit query varsized in list filter: execution",
            "value": 0.367,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested json scan: compilation",
            "value": 6.829,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.9 ssaCreation=0.695 irGeneration=0.653 irPasses.noThrowInference=0.00682 irPasses.exceptionRegionPreparation=0.0598 asmjit.compile=3.34 backend=0.0531 other=0.15"
          },
          {
            "name": "asmjit query nested json scan: execution",
            "value": 0.464,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query widest schema scan: compilation",
            "value": 19579.6,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.81e+04 ssaCreation=369 irGeneration=195 irPasses.noThrowInference=0.593 irPasses.exceptionRegionPreparation=3.2 asmjit.compile=906 backend=0.0654 other=10.6"
          },
          {
            "name": "asmjit query widest schema scan: execution",
            "value": 0.976,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "asmjit query tumbling all aggregates: compilation",
            "value": 29.014,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=9.83 ssaCreation=3.7 irGeneration=2.56 irPasses.noThrowInference=0.0231 irPasses.exceptionRegionPreparation=0.187 asmjit.compile=11.8 backend=0.0589 other=0.608"
          },
          {
            "name": "asmjit query tumbling all aggregates: execution",
            "value": 0.796,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling median of expression: compilation",
            "value": 17.063,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds\npasses tracing=4.59 ssaCreation=2.73 irGeneration=1.75 irPasses.noThrowInference=0.0164 irPasses.exceptionRegionPreparation=0.16 asmjit.compile=7.17 backend=0.0611 other=0.418"
          },
          {
            "name": "asmjit query tumbling median of expression: execution",
            "value": 0.851,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding group count: compilation",
            "value": 15.045,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=6.02 ssaCreation=1.71 irGeneration=1.42 irPasses.noThrowInference=0.0161 irPasses.exceptionRegionPreparation=0.0657 asmjit.compile=5.39 backend=0.0515 other=0.368"
          },
          {
            "name": "asmjit query sliding group count: execution",
            "value": 0.868,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query aggregation of union: compilation",
            "value": 11.637,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds\npasses tracing=3.23 ssaCreation=1.11 irGeneration=1.13 irPasses.noThrowInference=0.0137 irPasses.exceptionRegionPreparation=0.121 asmjit.compile=5.51 backend=0.0639 other=0.462"
          },
          {
            "name": "asmjit query aggregation of union: execution",
            "value": 0.626,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling left outer join: compilation",
            "value": 212.835,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=49 ssaCreation=23.6 irGeneration=16.1 irPasses.noThrowInference=0.122 irPasses.exceptionRegionPreparation=2.05 asmjit.compile=118 backend=0.0624 other=2.78"
          },
          {
            "name": "asmjit query tumbling left outer join: execution",
            "value": 29.921,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling full outer join: compilation",
            "value": 209.55,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=49 ssaCreation=22.9 irGeneration=16.1 irPasses.noThrowInference=0.131 irPasses.exceptionRegionPreparation=2.01 asmjit.compile=117 backend=0.0659 other=2.9"
          },
          {
            "name": "asmjit query tumbling full outer join: execution",
            "value": 33.08,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding right outer join: compilation",
            "value": 215.318,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=49.8 ssaCreation=24 irGeneration=16.1 irPasses.noThrowInference=0.143 irPasses.exceptionRegionPreparation=2.1 asmjit.compile=119 backend=0.0649 other=3.19"
          },
          {
            "name": "asmjit query sliding right outer join: execution",
            "value": 1.092,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding inner join: compilation",
            "value": 83.985,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds\npasses tracing=27.4 ssaCreation=8.53 irGeneration=6.66 irPasses.noThrowInference=0.0651 irPasses.exceptionRegionPreparation=0.96 asmjit.compile=38.5 backend=0.0625 other=1.55"
          },
          {
            "name": "asmjit query sliding inner join: execution",
            "value": 0.873,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested join quoted identifiers: compilation",
            "value": 83.058,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds\npasses tracing=27.2 ssaCreation=8.62 irGeneration=6.69 irPasses.noThrowInference=0.0622 irPasses.exceptionRegionPreparation=0.995 asmjit.compile=37.6 backend=0.0637 other=1.58"
          },
          {
            "name": "asmjit query nested join quoted identifiers: execution",
            "value": 1.014,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query medical cast filter: compilation",
            "value": 39.153,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=17.2 ssaCreation=4.49 irGeneration=3.55 irPasses.noThrowInference=0.0229 irPasses.exceptionRegionPreparation=0.216 asmjit.compile=13.1 backend=0.0533 other=0.555"
          },
          {
            "name": "asmjit query medical cast filter: execution",
            "value": 0.92,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark scan: compilation",
            "value": 9.655,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=4.12 ssaCreation=1.41 irGeneration=1.19 irPasses.noThrowInference=0.0109 irPasses.exceptionRegionPreparation=0.106 backend=2.63 other=0.195"
          },
          {
            "name": "bc query nexmark scan: execution",
            "value": 33.128,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q1 map: compilation",
            "value": 3.73,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.62 ssaCreation=0.425 irGeneration=0.488 irPasses.noThrowInference=0.00571 irPasses.exceptionRegionPreparation=0.0587 backend=0.923 other=0.193"
          },
          {
            "name": "bc query nexmark q1 map: execution",
            "value": 17.169,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: compilation",
            "value": 65.761,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=28.4 ssaCreation=9.14 irGeneration=8.08 irPasses.noThrowInference=0.0637 irPasses.exceptionRegionPreparation=1.02 backend=17.5 other=1.66"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: execution",
            "value": 194.083,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "bc query lrb sliding group count: compilation",
            "value": 13.571,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds\npasses tracing=6.27 ssaCreation=1.78 irGeneration=1.59 irPasses.noThrowInference=0.0142 irPasses.exceptionRegionPreparation=0.123 backend=3.36 other=0.36"
          },
          {
            "name": "bc query lrb sliding group count: execution",
            "value": 1029.502,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: compilation",
            "value": 27.613,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=14.9 ssaCreation=3.51 irGeneration=2.58 irPasses.noThrowInference=0.0317 irPasses.exceptionRegionPreparation=0.16 backend=5.87 other=0.67"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: execution",
            "value": 24.032,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query debs union: compilation",
            "value": 9.526,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds\npasses tracing=4.44 ssaCreation=1.07 irGeneration=1.2 irPasses.noThrowInference=0.0135 irPasses.exceptionRegionPreparation=0.0908 backend=2.32 other=0.377"
          },
          {
            "name": "bc query debs union: execution",
            "value": 60.313,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds"
          },
          {
            "name": "bc query wide arithmetic expression: compilation",
            "value": 4.73,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.32 ssaCreation=0.598 irGeneration=0.553 irPasses.noThrowInference=0.00667 irPasses.exceptionRegionPreparation=0.0517 backend=1.08 other=0.141"
          },
          {
            "name": "bc query wide arithmetic expression: execution",
            "value": 0.461,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested maps: compilation",
            "value": 4.906,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds\npasses tracing=2.07 ssaCreation=0.615 irGeneration=0.623 irPasses.noThrowInference=0.00728 irPasses.exceptionRegionPreparation=0.0775 backend=1.25 other=0.255"
          },
          {
            "name": "bc query nested maps: execution",
            "value": 0.534,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query round all integer widths: compilation",
            "value": 14.191,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=8.11 ssaCreation=1.5 irGeneration=1.33 irPasses.noThrowInference=0.0145 irPasses.exceptionRegionPreparation=0.121 backend=2.86 other=0.239"
          },
          {
            "name": "bc query round all integer widths: execution",
            "value": 0.613,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query string concat: compilation",
            "value": 5.226,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=2.18 ssaCreation=0.648 irGeneration=0.734 irPasses.noThrowInference=0.00766 irPasses.exceptionRegionPreparation=0.0817 backend=1.34 other=0.209"
          },
          {
            "name": "bc query string concat: execution",
            "value": 0.521,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested json scan: compilation",
            "value": 4.74,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.92 ssaCreation=0.701 irGeneration=0.654 irPasses.noThrowInference=0.00668 irPasses.exceptionRegionPreparation=0.0595 backend=1.26 other=0.15"
          },
          {
            "name": "bc query nested json scan: execution",
            "value": 0.488,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding group count: compilation",
            "value": 13.175,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=6.4 ssaCreation=1.83 irGeneration=1.47 irPasses.noThrowInference=0.0155 irPasses.exceptionRegionPreparation=0.0632 backend=2.95 other=0.356"
          },
          {
            "name": "bc query sliding group count: execution",
            "value": 1.161,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query aggregation of union: compilation",
            "value": 9.357,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds\npasses tracing=3.7 ssaCreation=1.28 irGeneration=1.31 irPasses.noThrowInference=0.0144 irPasses.exceptionRegionPreparation=0.13 backend=2.55 other=0.425"
          },
          {
            "name": "bc query aggregation of union: execution",
            "value": 1.014,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding inner join: compilation",
            "value": 66.164,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds\npasses tracing=30.1 ssaCreation=8.9 irGeneration=7.37 irPasses.noThrowInference=0.0657 irPasses.exceptionRegionPreparation=1.03 backend=17.2 other=1.53"
          },
          {
            "name": "bc query sliding inner join: execution",
            "value": 1.322,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested join quoted identifiers: compilation",
            "value": 66.17,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds\npasses tracing=29.8 ssaCreation=8.77 irGeneration=7.31 irPasses.noThrowInference=0.0632 irPasses.exceptionRegionPreparation=0.972 backend=17.4 other=1.51"
          },
          {
            "name": "bc query nested join quoted identifiers: execution",
            "value": 1.743,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark scan: compilation",
            "value": 9.342,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=4.12 ssaCreation=1.38 irGeneration=1.19 irPasses.noThrowInference=0.0119 irPasses.exceptionRegionPreparation=0.106 backend=2.32 other=0.2"
          },
          {
            "name": "tbc query nexmark scan: execution",
            "value": 9.287,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q1 map: compilation",
            "value": 3.782,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.62 ssaCreation=0.441 irGeneration=0.519 irPasses.noThrowInference=0.0061 irPasses.exceptionRegionPreparation=0.0571 backend=0.969 other=0.186"
          },
          {
            "name": "tbc query nexmark q1 map: execution",
            "value": 6.919,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q2 filter: compilation",
            "value": 11.202,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=5.24 ssaCreation=1.67 irGeneration=1.26 irPasses.noThrowInference=0.0125 irPasses.exceptionRegionPreparation=0.111 backend=2.65 other=0.21"
          },
          {
            "name": "tbc query nexmark q2 filter: execution",
            "value": 4.896,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: compilation",
            "value": 66.166,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=28.5 ssaCreation=9.35 irGeneration=8.19 irPasses.noThrowInference=0.0678 irPasses.exceptionRegionPreparation=1 backend=17 other=1.62"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: execution",
            "value": 36.988,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: compilation",
            "value": 308.126,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=109 ssaCreation=60.1 irGeneration=37.1 irPasses.noThrowInference=0.243 irPasses.exceptionRegionPreparation=4.46 backend=90.3 other=5.75"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: execution",
            "value": 37.972,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: compilation",
            "value": 255.125,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=94.7 ssaCreation=48.2 irGeneration=31.7 irPasses.noThrowInference=0.216 irPasses.exceptionRegionPreparation=4.17 backend=68.5 other=5.31"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: execution",
            "value": 12.607,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb filter group sum: compilation",
            "value": 18.333,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=10.7 ssaCreation=2.01 irGeneration=1.67 irPasses.noThrowInference=0.0135 irPasses.exceptionRegionPreparation=0.0908 backend=3.5 other=0.406"
          },
          {
            "name": "tbc query ysb filter group sum: execution",
            "value": 4.229,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb varsized filter group count: compilation",
            "value": 20.102,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=11.2 ssaCreation=2.59 irGeneration=1.84 irPasses.noThrowInference=0.0143 irPasses.exceptionRegionPreparation=0.0993 backend=3.8 other=0.423"
          },
          {
            "name": "tbc query ysb varsized filter group count: execution",
            "value": 2.223,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group avg: compilation",
            "value": 16.609,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds\npasses tracing=7.3 ssaCreation=2.58 irGeneration=1.97 irPasses.noThrowInference=0.02 irPasses.exceptionRegionPreparation=0.163 backend=4.21 other=0.389"
          },
          {
            "name": "tbc query lrb sliding group avg: execution",
            "value": 363.588,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group count: compilation",
            "value": 13.535,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds\npasses tracing=6.38 ssaCreation=1.77 irGeneration=1.57 irPasses.noThrowInference=0.0162 irPasses.exceptionRegionPreparation=0.12 backend=3.29 other=0.346"
          },
          {
            "name": "tbc query lrb sliding group count: execution",
            "value": 186.027,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: compilation",
            "value": 19.188,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=11.4 ssaCreation=2 irGeneration=1.73 irPasses.noThrowInference=0.0141 irPasses.exceptionRegionPreparation=0.0933 backend=3.54 other=0.394"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: execution",
            "value": 8.708,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: compilation",
            "value": 27.963,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=14.7 ssaCreation=3.47 irGeneration=2.57 irPasses.noThrowInference=0.0274 irPasses.exceptionRegionPreparation=0.178 backend=6.25 other=0.492"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: execution",
            "value": 7.243,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs range filter: compilation",
            "value": 11.026,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=5.06 ssaCreation=1.73 irGeneration=1.27 irPasses.noThrowInference=0.0112 irPasses.exceptionRegionPreparation=0.0988 backend=2.65 other=0.21"
          },
          {
            "name": "tbc query debs range filter: execution",
            "value": 4.52,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs union: compilation",
            "value": 9.653,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds\npasses tracing=4.45 ssaCreation=1.03 irGeneration=1.21 irPasses.noThrowInference=0.0139 irPasses.exceptionRegionPreparation=0.0958 backend=2.42 other=0.377"
          },
          {
            "name": "tbc query debs union: execution",
            "value": 18.441,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc query wide arithmetic expression: compilation",
            "value": 4.795,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.35 ssaCreation=0.617 irGeneration=0.522 irPasses.noThrowInference=0.00604 irPasses.exceptionRegionPreparation=0.0523 backend=1.09 other=0.138"
          },
          {
            "name": "tbc query wide arithmetic expression: execution",
            "value": 0.884,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested maps: compilation",
            "value": 4.964,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds\npasses tracing=2.08 ssaCreation=0.607 irGeneration=0.669 irPasses.noThrowInference=0.00689 irPasses.exceptionRegionPreparation=0.0814 backend=1.23 other=0.256"
          },
          {
            "name": "tbc query nested maps: execution",
            "value": 0.965,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query round all integer widths: compilation",
            "value": 14.053,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=8.18 ssaCreation=1.5 irGeneration=1.32 irPasses.noThrowInference=0.0131 irPasses.exceptionRegionPreparation=0.122 backend=2.68 other=0.215"
          },
          {
            "name": "tbc query round all integer widths: execution",
            "value": 1.029,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query string concat: compilation",
            "value": 5.154,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=2.17 ssaCreation=0.647 irGeneration=0.67 irPasses.noThrowInference=0.00742 irPasses.exceptionRegionPreparation=0.0785 backend=1.36 other=0.21"
          },
          {
            "name": "tbc query string concat: execution",
            "value": 0.944,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query filter on string concat: compilation",
            "value": 7.549,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.54 ssaCreation=1.12 irGeneration=0.932 irPasses.noThrowInference=0.00917 irPasses.exceptionRegionPreparation=0.0484 backend=1.73 other=0.181"
          },
          {
            "name": "tbc query filter on string concat: execution",
            "value": 0.958,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query varsized in list filter: compilation",
            "value": 6.156,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.74 ssaCreation=0.883 irGeneration=0.795 irPasses.noThrowInference=0.00852 irPasses.exceptionRegionPreparation=0.0565 backend=1.47 other=0.161"
          },
          {
            "name": "tbc query varsized in list filter: execution",
            "value": 0.924,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested json scan: compilation",
            "value": 4.705,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.92 ssaCreation=0.696 irGeneration=0.653 irPasses.noThrowInference=0.00694 irPasses.exceptionRegionPreparation=0.0573 backend=1.24 other=0.145"
          },
          {
            "name": "tbc query nested json scan: execution",
            "value": 0.938,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query widest schema scan: compilation",
            "value": 17616.561,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.63e+04 ssaCreation=375 irGeneration=193 irPasses.noThrowInference=0.531 irPasses.exceptionRegionPreparation=3.07 backend=741 other=9.34"
          },
          {
            "name": "tbc query widest schema scan: execution",
            "value": 1.475,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc query tumbling all aggregates: compilation",
            "value": 23.352,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=10.5 ssaCreation=3.69 irGeneration=2.67 irPasses.noThrowInference=0.0252 irPasses.exceptionRegionPreparation=0.192 backend=5.66 other=0.606"
          },
          {
            "name": "tbc query tumbling all aggregates: execution",
            "value": 1.591,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling median of expression: compilation",
            "value": 13.926,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds\npasses tracing=4.93 ssaCreation=2.7 irGeneration=1.84 irPasses.noThrowInference=0.0168 irPasses.exceptionRegionPreparation=0.16 backend=3.79 other=0.358"
          },
          {
            "name": "tbc query tumbling median of expression: execution",
            "value": 1.517,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding group count: compilation",
            "value": 13.044,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=6.39 ssaCreation=1.82 irGeneration=1.47 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.0634 backend=2.92 other=0.348"
          },
          {
            "name": "tbc query sliding group count: execution",
            "value": 1.436,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query aggregation of union: compilation",
            "value": 9.294,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds\npasses tracing=3.7 ssaCreation=1.28 irGeneration=1.29 irPasses.noThrowInference=0.0151 irPasses.exceptionRegionPreparation=0.133 backend=2.49 other=0.41"
          },
          {
            "name": "tbc query aggregation of union: execution",
            "value": 1.386,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling left outer join: compilation",
            "value": 133.675,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=51.2 ssaCreation=23.4 irGeneration=16.7 irPasses.noThrowInference=0.13 irPasses.exceptionRegionPreparation=2.09 backend=36.7 other=2.97"
          },
          {
            "name": "tbc query tumbling left outer join: execution",
            "value": 98.704,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling full outer join: compilation",
            "value": 133.939,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=51 ssaCreation=24.2 irGeneration=16.9 irPasses.noThrowInference=0.141 irPasses.exceptionRegionPreparation=2.12 backend=37.2 other=3.28"
          },
          {
            "name": "tbc query tumbling full outer join: execution",
            "value": 110.768,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding right outer join: compilation",
            "value": 134.329,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=50.9 ssaCreation=23.8 irGeneration=16.8 irPasses.noThrowInference=0.138 irPasses.exceptionRegionPreparation=2.07 backend=37 other=3.11"
          },
          {
            "name": "tbc query sliding right outer join: execution",
            "value": 2.513,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding inner join: compilation",
            "value": 65.827,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds\npasses tracing=30.1 ssaCreation=8.86 irGeneration=7.31 irPasses.noThrowInference=0.061 irPasses.exceptionRegionPreparation=0.999 backend=17 other=1.55"
          },
          {
            "name": "tbc query sliding inner join: execution",
            "value": 2.27,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested join quoted identifiers: compilation",
            "value": 66.054,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds\npasses tracing=29.8 ssaCreation=9.01 irGeneration=7.39 irPasses.noThrowInference=0.068 irPasses.exceptionRegionPreparation=1.01 backend=17.1 other=1.61"
          },
          {
            "name": "tbc query nested join quoted identifiers: execution",
            "value": 2.393,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds"
          },
          {
            "name": "tbc query medical cast filter: compilation",
            "value": 33.698,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=17.9 ssaCreation=4.6 irGeneration=3.59 irPasses.noThrowInference=0.029 irPasses.exceptionRegionPreparation=0.212 backend=6.79 other=0.565"
          },
          {
            "name": "tbc query medical cast filter: execution",
            "value": 1.744,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark scan: compilation",
            "value": 9.825,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=4.14 ssaCreation=1.36 irGeneration=1.18 irPasses.noThrowInference=0.0103 irPasses.exceptionRegionPreparation=0.102 backend=2.84 other=0.198"
          },
          {
            "name": "tbc-jit query nexmark scan: execution",
            "value": 8.672,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q1 map: compilation",
            "value": 4.149,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.56 ssaCreation=0.434 irGeneration=0.52 irPasses.noThrowInference=0.0058 irPasses.exceptionRegionPreparation=0.0586 backend=1.36 other=0.195"
          },
          {
            "name": "tbc-jit query nexmark q1 map: execution",
            "value": 6.181,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: compilation",
            "value": 11.63,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=5.19 ssaCreation=1.66 irGeneration=1.24 irPasses.noThrowInference=0.013 irPasses.exceptionRegionPreparation=0.124 backend=3.14 other=0.21"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: execution",
            "value": 4.264,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: compilation",
            "value": 67.524,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=28.2 ssaCreation=9.58 irGeneration=8.1 irPasses.noThrowInference=0.0625 irPasses.exceptionRegionPreparation=0.975 backend=18.8 other=1.66"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: execution",
            "value": 29.072,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: compilation",
            "value": 310.268,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=109 ssaCreation=57.2 irGeneration=37.4 irPasses.noThrowInference=0.236 irPasses.exceptionRegionPreparation=4.6 backend=95.8 other=6.04"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: execution",
            "value": 32.54,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: compilation",
            "value": 253.973,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=93.8 ssaCreation=48.9 irGeneration=31.1 irPasses.noThrowInference=0.209 irPasses.exceptionRegionPreparation=4.08 backend=71.6 other=5.04"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: execution",
            "value": 10.843,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb filter group sum: compilation",
            "value": 18.894,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=10.6 ssaCreation=1.98 irGeneration=1.67 irPasses.noThrowInference=0.0161 irPasses.exceptionRegionPreparation=0.0873 backend=4.09 other=0.416"
          },
          {
            "name": "tbc-jit query ysb filter group sum: execution",
            "value": 3.65,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: compilation",
            "value": 20.705,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=11.3 ssaCreation=2.65 irGeneration=1.85 irPasses.noThrowInference=0.0168 irPasses.exceptionRegionPreparation=0.1 backend=4.39 other=0.385"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: execution",
            "value": 2.028,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: compilation",
            "value": 17.395,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds\npasses tracing=7.35 ssaCreation=2.65 irGeneration=1.94 irPasses.noThrowInference=0.0176 irPasses.exceptionRegionPreparation=0.163 backend=4.85 other=0.402"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: execution",
            "value": 202.047,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group count: compilation",
            "value": 14.178,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds\npasses tracing=6.38 ssaCreation=1.77 irGeneration=1.57 irPasses.noThrowInference=0.0151 irPasses.exceptionRegionPreparation=0.118 backend=3.95 other=0.354"
          },
          {
            "name": "tbc-jit query lrb sliding group count: execution",
            "value": 139.976,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: compilation",
            "value": 19.605,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=11.2 ssaCreation=1.96 irGeneration=1.68 irPasses.noThrowInference=0.0145 irPasses.exceptionRegionPreparation=0.0917 backend=4.1 other=0.438"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: execution",
            "value": 7.755,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: compilation",
            "value": 28.748,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=14.8 ssaCreation=3.45 irGeneration=2.58 irPasses.noThrowInference=0.0259 irPasses.exceptionRegionPreparation=0.161 backend=7.21 other=0.498"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: execution",
            "value": 6.238,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs range filter: compilation",
            "value": 11.519,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=5.1 ssaCreation=1.72 irGeneration=1.29 irPasses.noThrowInference=0.0114 irPasses.exceptionRegionPreparation=0.101 backend=3.1 other=0.21"
          },
          {
            "name": "tbc-jit query debs range filter: execution",
            "value": 4.122,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs union: compilation",
            "value": 10.201,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds\npasses tracing=4.44 ssaCreation=1.05 irGeneration=1.2 irPasses.noThrowInference=0.0138 irPasses.exceptionRegionPreparation=0.0882 backend=3.03 other=0.412"
          },
          {
            "name": "tbc-jit query debs union: execution",
            "value": 16.287,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: compilation",
            "value": 5.137,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.3 ssaCreation=0.601 irGeneration=0.55 irPasses.noThrowInference=0.00599 irPasses.exceptionRegionPreparation=0.0522 backend=1.49 other=0.145"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: execution",
            "value": 0.914,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested maps: compilation",
            "value": 5.375,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds\npasses tracing=2.06 ssaCreation=0.571 irGeneration=0.665 irPasses.noThrowInference=0.00708 irPasses.exceptionRegionPreparation=0.082 backend=1.71 other=0.259"
          },
          {
            "name": "tbc-jit query nested maps: execution",
            "value": 0.959,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query round all integer widths: compilation",
            "value": 14.544,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=8.15 ssaCreation=1.48 irGeneration=1.32 irPasses.noThrowInference=0.0144 irPasses.exceptionRegionPreparation=0.122 backend=3.19 other=0.219"
          },
          {
            "name": "tbc-jit query round all integer widths: execution",
            "value": 0.993,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query string concat: compilation",
            "value": 5.647,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=2.19 ssaCreation=0.67 irGeneration=0.694 irPasses.noThrowInference=0.00756 irPasses.exceptionRegionPreparation=0.0848 backend=1.79 other=0.211"
          },
          {
            "name": "tbc-jit query string concat: execution",
            "value": 0.96,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query filter on string concat: compilation",
            "value": 8.229,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.64 ssaCreation=1.18 irGeneration=0.958 irPasses.noThrowInference=0.00948 irPasses.exceptionRegionPreparation=0.0545 backend=2.25 other=0.179"
          },
          {
            "name": "tbc-jit query filter on string concat: execution",
            "value": 0.946,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query varsized in list filter: compilation",
            "value": 6.467,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.68 ssaCreation=0.891 irGeneration=0.793 irPasses.noThrowInference=0.00805 irPasses.exceptionRegionPreparation=0.0564 backend=1.87 other=0.161"
          },
          {
            "name": "tbc-jit query varsized in list filter: execution",
            "value": 0.872,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested json scan: compilation",
            "value": 5.096,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.93 ssaCreation=0.72 irGeneration=0.624 irPasses.noThrowInference=0.00663 irPasses.exceptionRegionPreparation=0.0536 backend=1.6 other=0.16"
          },
          {
            "name": "tbc-jit query nested json scan: execution",
            "value": 0.902,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query widest schema scan: compilation",
            "value": 17859.55,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.65e+04 ssaCreation=371 irGeneration=194 irPasses.noThrowInference=0.526 irPasses.exceptionRegionPreparation=3.13 backend=787 other=9.4"
          },
          {
            "name": "tbc-jit query widest schema scan: execution",
            "value": 1.775,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: compilation",
            "value": 24.306,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=10.4 ssaCreation=3.8 irGeneration=2.66 irPasses.noThrowInference=0.0259 irPasses.exceptionRegionPreparation=0.198 backend=6.48 other=0.585"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: execution",
            "value": 1.517,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling median of expression: compilation",
            "value": 14.377,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds\npasses tracing=4.99 ssaCreation=2.71 irGeneration=1.85 irPasses.noThrowInference=0.0162 irPasses.exceptionRegionPreparation=0.163 backend=4.3 other=0.374"
          },
          {
            "name": "tbc-jit query tumbling median of expression: execution",
            "value": 1.51,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding group count: compilation",
            "value": 13.446,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=6.31 ssaCreation=1.81 irGeneration=1.47 irPasses.noThrowInference=0.0158 irPasses.exceptionRegionPreparation=0.0638 backend=3.39 other=0.349"
          },
          {
            "name": "tbc-jit query sliding group count: execution",
            "value": 1.412,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query aggregation of union: compilation",
            "value": 9.8,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds\npasses tracing=3.68 ssaCreation=1.22 irGeneration=1.3 irPasses.noThrowInference=0.0136 irPasses.exceptionRegionPreparation=0.134 backend=3.07 other=0.433"
          },
          {
            "name": "tbc-jit query aggregation of union: execution",
            "value": 1.336,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling left outer join: compilation",
            "value": 135.93,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=50.9 ssaCreation=23.4 irGeneration=16.8 irPasses.noThrowInference=0.143 irPasses.exceptionRegionPreparation=2.05 backend=40 other=3.02"
          },
          {
            "name": "tbc-jit query tumbling left outer join: execution",
            "value": 82.851,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling full outer join: compilation",
            "value": 136.434,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=50.6 ssaCreation=23.7 irGeneration=16.8 irPasses.noThrowInference=0.132 irPasses.exceptionRegionPreparation=2.08 backend=39.7 other=2.95"
          },
          {
            "name": "tbc-jit query tumbling full outer join: execution",
            "value": 94.159,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding right outer join: compilation",
            "value": 137.269,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=51.3 ssaCreation=23.8 irGeneration=16.8 irPasses.noThrowInference=0.133 irPasses.exceptionRegionPreparation=2.08 backend=40 other=3.05"
          },
          {
            "name": "tbc-jit query sliding right outer join: execution",
            "value": 2.573,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding inner join: compilation",
            "value": 67.38,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds\npasses tracing=30 ssaCreation=8.81 irGeneration=7.3 irPasses.noThrowInference=0.0608 irPasses.exceptionRegionPreparation=1.02 backend=18.7 other=1.48"
          },
          {
            "name": "tbc-jit query sliding inner join: execution",
            "value": 2.294,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: compilation",
            "value": 67.889,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds\npasses tracing=29.8 ssaCreation=8.89 irGeneration=7.45 irPasses.noThrowInference=0.0742 irPasses.exceptionRegionPreparation=1.03 backend=18.9 other=1.6"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: execution",
            "value": 2.306,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query medical cast filter: compilation",
            "value": 34.568,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=17.8 ssaCreation=4.7 irGeneration=3.59 irPasses.noThrowInference=0.0299 irPasses.exceptionRegionPreparation=0.214 backend=7.56 other=0.526"
          },
          {
            "name": "tbc-jit query medical cast filter: execution",
            "value": 1.709,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark scan: compilation",
            "value": 273.593,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=4.1 ssaCreation=1.36 irGeneration=1.18 irPasses.noThrowInference=0.0111 irPasses.exceptionRegionPreparation=0.107 cpp.loweringFromIR=2.29 cpp.compile=264 other=0.24"
          },
          {
            "name": "cpp query nexmark scan: execution",
            "value": 5.16,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q1 map: compilation",
            "value": 280.395,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.6 ssaCreation=0.434 irGeneration=0.497 irPasses.noThrowInference=0.00582 irPasses.exceptionRegionPreparation=0.056 cpp.loweringFromIR=1.27 cpp.compile=276 other=0.267"
          },
          {
            "name": "cpp query nexmark q1 map: execution",
            "value": 4.207,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q2 filter: compilation",
            "value": 285.951,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=5.23 ssaCreation=1.69 irGeneration=1.26 irPasses.noThrowInference=0.0127 irPasses.exceptionRegionPreparation=0.112 cpp.loweringFromIR=2.62 cpp.compile=275 other=0.252"
          },
          {
            "name": "cpp query nexmark q2 filter: execution",
            "value": 3.18,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: compilation",
            "value": 2242.552,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=28.1 ssaCreation=9.38 irGeneration=8.23 irPasses.noThrowInference=0.0713 irPasses.exceptionRegionPreparation=1.02 cpp.loweringFromIR=16.8 cpp.compile=2.18e+03 backend=0.0303 other=2.2"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: execution",
            "value": 22.107,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: compilation",
            "value": 4054.184,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=108 ssaCreation=55.5 irGeneration=36.6 irPasses.noThrowInference=0.239 irPasses.exceptionRegionPreparation=4.51 cpp.loweringFromIR=52.3 cpp.compile=3.79e+03 backend=0.00985 other=5.97"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: execution",
            "value": 21.371,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: compilation",
            "value": 3683.73,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=92.3 ssaCreation=49.2 irGeneration=30.9 irPasses.noThrowInference=0.222 irPasses.exceptionRegionPreparation=4.16 cpp.loweringFromIR=46.3 cpp.compile=3.46e+03 backend=0.0102 other=5.48"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: execution",
            "value": 8.38,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb filter group sum: compilation",
            "value": 420,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=10.6 ssaCreation=1.97 irGeneration=1.69 irPasses.noThrowInference=0.0158 irPasses.exceptionRegionPreparation=0.0921 cpp.loweringFromIR=3.51 cpp.compile=401 backend=0.00561 other=0.515"
          },
          {
            "name": "cpp query ysb filter group sum: execution",
            "value": 2.841,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb varsized filter group count: compilation",
            "value": 421.787,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=11.2 ssaCreation=2.63 irGeneration=1.86 irPasses.noThrowInference=0.0176 irPasses.exceptionRegionPreparation=0.101 cpp.loweringFromIR=3.66 cpp.compile=402 backend=0.00585 other=0.542"
          },
          {
            "name": "cpp query ysb varsized filter group count: execution",
            "value": 1.652,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group avg: compilation",
            "value": 560.26,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds\npasses tracing=7.17 ssaCreation=2.62 irGeneration=1.93 irPasses.noThrowInference=0.0186 irPasses.exceptionRegionPreparation=0.164 cpp.loweringFromIR=4.22 cpp.compile=544 backend=0.00814 other=0.485"
          },
          {
            "name": "cpp query lrb sliding group avg: execution",
            "value": 191.232,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group count: compilation",
            "value": 507.228,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds\npasses tracing=6.47 ssaCreation=1.81 irGeneration=1.6 irPasses.noThrowInference=0.0177 irPasses.exceptionRegionPreparation=0.126 cpp.loweringFromIR=3.58 cpp.compile=493 backend=0.00738 other=0.503"
          },
          {
            "name": "cpp query lrb sliding group count: execution",
            "value": 77.169,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: compilation",
            "value": 425.803,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=11.2 ssaCreation=1.98 irGeneration=1.69 irPasses.noThrowInference=0.0153 irPasses.exceptionRegionPreparation=0.0925 cpp.loweringFromIR=3.85 cpp.compile=406 backend=0.00522 other=0.516"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: execution",
            "value": 6.238,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: compilation",
            "value": 602.717,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=14.8 ssaCreation=3.44 irGeneration=2.55 irPasses.noThrowInference=0.0244 irPasses.exceptionRegionPreparation=0.162 cpp.loweringFromIR=5.94 cpp.compile=575 backend=0.00537 other=0.717"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: execution",
            "value": 5.143,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs range filter: compilation",
            "value": 283.126,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=5.08 ssaCreation=1.75 irGeneration=1.27 irPasses.noThrowInference=0.0128 irPasses.exceptionRegionPreparation=0.101 cpp.loweringFromIR=2.59 cpp.compile=272 other=0.256"
          },
          {
            "name": "cpp query debs range filter: execution",
            "value": 2.931,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs union: compilation",
            "value": 582.799,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds\npasses tracing=4.45 ssaCreation=1.11 irGeneration=1.17 irPasses.noThrowInference=0.0132 irPasses.exceptionRegionPreparation=0.105 cpp.loweringFromIR=3 cpp.compile=572 backend=0.00928 other=0.55"
          },
          {
            "name": "cpp query debs union: execution",
            "value": 9.718,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 4 pipelines, 5 rounds"
          },
          {
            "name": "cpp query wide arithmetic expression: compilation",
            "value": 196.895,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.31 ssaCreation=0.598 irGeneration=0.55 irPasses.noThrowInference=0.00586 irPasses.exceptionRegionPreparation=0.0519 cpp.loweringFromIR=1.29 cpp.compile=192 other=0.194"
          },
          {
            "name": "cpp query wide arithmetic expression: execution",
            "value": 0.526,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested maps: compilation",
            "value": 396.236,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds\npasses tracing=2.09 ssaCreation=0.598 irGeneration=0.711 irPasses.noThrowInference=0.00863 irPasses.exceptionRegionPreparation=0.0821 cpp.loweringFromIR=1.59 cpp.compile=391 backend=0.00701 other=0.373"
          },
          {
            "name": "cpp query nested maps: execution",
            "value": 0.75,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query round all integer widths: compilation",
            "value": 347.403,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=8.23 ssaCreation=1.47 irGeneration=1.32 irPasses.noThrowInference=0.0145 irPasses.exceptionRegionPreparation=0.123 cpp.loweringFromIR=3.1 cpp.compile=333 other=0.276"
          },
          {
            "name": "cpp query round all integer widths: execution",
            "value": 0.697,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query string concat: compilation",
            "value": 314.329,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=2.17 ssaCreation=0.683 irGeneration=0.688 irPasses.noThrowInference=0.00757 irPasses.exceptionRegionPreparation=0.0831 cpp.loweringFromIR=1.6 cpp.compile=309 other=0.293"
          },
          {
            "name": "cpp query string concat: execution",
            "value": 0.646,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query filter on string concat: compilation",
            "value": 227.351,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.53 ssaCreation=1.11 irGeneration=0.934 irPasses.noThrowInference=0.00878 irPasses.exceptionRegionPreparation=0.0486 cpp.loweringFromIR=1.97 cpp.compile=220 other=0.22"
          },
          {
            "name": "cpp query filter on string concat: execution",
            "value": 0.553,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query varsized in list filter: compilation",
            "value": 215.126,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.72 ssaCreation=0.883 irGeneration=0.794 irPasses.noThrowInference=0.00758 irPasses.exceptionRegionPreparation=0.0561 cpp.loweringFromIR=1.73 cpp.compile=209 other=0.199"
          },
          {
            "name": "cpp query varsized in list filter: execution",
            "value": 0.528,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested json scan: compilation",
            "value": 218.383,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.94 ssaCreation=0.722 irGeneration=0.66 irPasses.noThrowInference=0.00728 irPasses.exceptionRegionPreparation=0.0597 cpp.loweringFromIR=1.49 cpp.compile=213 other=0.2"
          },
          {
            "name": "cpp query nested json scan: execution",
            "value": 0.576,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query widest schema scan: compilation",
            "value": 24432.986,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.66e+04 ssaCreation=386 irGeneration=195 irPasses.noThrowInference=0.538 irPasses.exceptionRegionPreparation=3.25 cpp.loweringFromIR=138 cpp.compile=7.12e+03 other=10.5"
          },
          {
            "name": "cpp query widest schema scan: execution",
            "value": 1.647,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "cpp query tumbling all aggregates: compilation",
            "value": 564.102,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=10.3 ssaCreation=3.87 irGeneration=2.65 irPasses.noThrowInference=0.0238 irPasses.exceptionRegionPreparation=0.197 cpp.loweringFromIR=5.49 cpp.compile=541 backend=0.00546 other=0.698"
          },
          {
            "name": "cpp query tumbling all aggregates: execution",
            "value": 1.254,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling median of expression: compilation",
            "value": 510.486,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds\npasses tracing=4.88 ssaCreation=2.74 irGeneration=1.87 irPasses.noThrowInference=0.0174 irPasses.exceptionRegionPreparation=0.159 cpp.loweringFromIR=3.61 cpp.compile=497 backend=0.00761 other=0.471"
          },
          {
            "name": "cpp query tumbling median of expression: execution",
            "value": 1.198,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding group count: compilation",
            "value": 362.108,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=6.32 ssaCreation=1.78 irGeneration=1.45 irPasses.noThrowInference=0.0153 irPasses.exceptionRegionPreparation=0.0658 cpp.loweringFromIR=3.05 cpp.compile=349 backend=0.00508 other=0.453"
          },
          {
            "name": "cpp query sliding group count: execution",
            "value": 1.123,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query aggregation of union: compilation",
            "value": 663.804,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds\npasses tracing=3.74 ssaCreation=1.31 irGeneration=1.29 irPasses.noThrowInference=0.015 irPasses.exceptionRegionPreparation=0.136 cpp.loweringFromIR=3.06 cpp.compile=654 backend=0.0123 other=0.627"
          },
          {
            "name": "cpp query aggregation of union: execution",
            "value": 1.296,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 5 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling left outer join: compilation",
            "value": 2654.566,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=51.1 ssaCreation=23.5 irGeneration=17 irPasses.noThrowInference=0.149 irPasses.exceptionRegionPreparation=2.13 cpp.loweringFromIR=29.6 cpp.compile=2.53e+03 backend=0.0092 other=3.42"
          },
          {
            "name": "cpp query tumbling left outer join: execution",
            "value": 46.698,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling full outer join: compilation",
            "value": 2659.381,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=51 ssaCreation=23.5 irGeneration=16.8 irPasses.noThrowInference=0.137 irPasses.exceptionRegionPreparation=2.06 cpp.loweringFromIR=29.4 cpp.compile=2.53e+03 backend=0.00884 other=3.2"
          },
          {
            "name": "cpp query tumbling full outer join: execution",
            "value": 50.54,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding right outer join: compilation",
            "value": 2628.468,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=50.4 ssaCreation=23.1 irGeneration=16.7 irPasses.noThrowInference=0.137 irPasses.exceptionRegionPreparation=2.1 cpp.loweringFromIR=29.1 cpp.compile=2.5e+03 backend=0.00869 other=3.12"
          },
          {
            "name": "cpp query sliding right outer join: execution",
            "value": 1.895,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding inner join: compilation",
            "value": 1627.455,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds\npasses tracing=29.6 ssaCreation=8.68 irGeneration=7.4 irPasses.noThrowInference=0.064 irPasses.exceptionRegionPreparation=0.977 cpp.loweringFromIR=16.2 cpp.compile=1.56e+03 backend=0.0105 other=1.76"
          },
          {
            "name": "cpp query sliding inner join: execution",
            "value": 1.872,
            "unit": "ms",
            "extra": "guide/guide12:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested join quoted identifiers: compilation",
            "value": 1723.632,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds\npasses tracing=29 ssaCreation=8.71 irGeneration=7.44 irPasses.noThrowInference=0.0688 irPasses.exceptionRegionPreparation=1.03 cpp.loweringFromIR=16.5 cpp.compile=1.66e+03 backend=0.0134 other=1.84"
          },
          {
            "name": "cpp query nested join quoted identifiers: execution",
            "value": 2.034,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 5 pipelines, 5 rounds"
          },
          {
            "name": "cpp query medical cast filter: compilation",
            "value": 626.033,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=17.6 ssaCreation=4.69 irGeneration=3.61 irPasses.noThrowInference=0.0242 irPasses.exceptionRegionPreparation=0.21 cpp.loweringFromIR=6.23 cpp.compile=593 backend=0.0055 other=0.677"
          },
          {
            "name": "cpp query medical cast filter: execution",
            "value": 1.318,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: compilation",
            "value": 63.705,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds\npasses tracing=4.13 ssaCreation=1.39 irGeneration=1.2 irPasses.noThrowInference=0.0116 irPasses.exceptionRegionPreparation=0.103 asmjit.compile=5.61 mlir.loweringFromIR=7.32 mlir.pipeline=16.8 llvm.optimizerBuild=0.00752 jit.compile=24.9 backend=1.3 other=1.09"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: execution",
            "value": 51.136,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: compilation",
            "value": 41.432,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 4 pipelines, 5 rounds\npasses tracing=1.46 ssaCreation=0.421 irGeneration=0.498 irPasses.noThrowInference=0.00715 irPasses.exceptionRegionPreparation=0.0635 asmjit.compile=2.53 mlir.loweringFromIR=4.68 mlir.pipeline=9.59 llvm.optimizerBuild=0.0122 jit.compile=19.1 backend=2.29 other=0.778"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: execution",
            "value": 22.363,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: compilation",
            "value": 69.818,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds\npasses tracing=5.25 ssaCreation=1.7 irGeneration=1.25 irPasses.noThrowInference=0.0129 irPasses.exceptionRegionPreparation=0.109 asmjit.compile=6.23 mlir.loweringFromIR=8.19 mlir.pipeline=18.3 llvm.optimizerBuild=0.0072 jit.compile=26.2 backend=1.28 other=1.22"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: execution",
            "value": 55.522,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 1252.018,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 24 pipelines, 5 rounds\npasses tracing=54.5 ssaCreation=14.6 irGeneration=12.1 irPasses.noThrowInference=0.0905 irPasses.exceptionRegionPreparation=1.17 asmjit.compile=59.4 mlir.loweringFromIR=113 mlir.pipeline=398 llvm.optimizerBuild=0.111 jit.compile=546 backend=16.6 other=11.6"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: execution",
            "value": 422.426,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 24 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: compilation",
            "value": 2156.032,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds\npasses tracing=121 ssaCreation=60.5 irGeneration=38 irPasses.noThrowInference=0.272 irPasses.exceptionRegionPreparation=4.66 asmjit.compile=278 mlir.loweringFromIR=348 mlir.pipeline=716 llvm.optimizerBuild=0.0348 jit.compile=534 backend=5.8 other=45.9"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: execution",
            "value": 1135.564,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1794.944,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds\npasses tracing=104 ssaCreation=48.9 irGeneration=31.5 irPasses.noThrowInference=0.227 irPasses.exceptionRegionPreparation=4.11 asmjit.compile=228 mlir.loweringFromIR=287 mlir.pipeline=573 llvm.optimizerBuild=0.0358 jit.compile=465 backend=5.23 other=35.5"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: execution",
            "value": 931.62,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: compilation",
            "value": 116.112,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=10.3 ssaCreation=1.9 irGeneration=1.68 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.0902 asmjit.compile=6.79 mlir.loweringFromIR=10.3 mlir.pipeline=23.6 llvm.optimizerBuild=0.0135 jit.compile=57.1 backend=2.44 other=1.67"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: execution",
            "value": 90.54,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: compilation",
            "value": 121.285,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds\npasses tracing=11 ssaCreation=2.5 irGeneration=1.88 irPasses.noThrowInference=0.0197 irPasses.exceptionRegionPreparation=0.0946 asmjit.compile=7.24 mlir.loweringFromIR=11.3 mlir.pipeline=26.1 llvm.optimizerBuild=0.0134 jit.compile=57.5 backend=2.41 other=1.76"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: execution",
            "value": 94.577,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: compilation",
            "value": 179.427,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 6 pipelines, 5 rounds\npasses tracing=8.09 ssaCreation=2.74 irGeneration=2.01 irPasses.noThrowInference=0.0197 irPasses.exceptionRegionPreparation=0.175 asmjit.compile=9.46 mlir.loweringFromIR=16.5 mlir.pipeline=49.1 llvm.optimizerBuild=0.0248 jit.compile=84 backend=3.69 other=2.31"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: execution",
            "value": 125.981,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: compilation",
            "value": 169.006,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 6 pipelines, 5 rounds\npasses tracing=7.34 ssaCreation=1.94 irGeneration=1.75 irPasses.noThrowInference=0.0163 irPasses.exceptionRegionPreparation=0.138 asmjit.compile=7.5 mlir.loweringFromIR=13.7 mlir.pipeline=37.8 llvm.optimizerBuild=0.0237 jit.compile=91.8 backend=3.69 other=1.98"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: execution",
            "value": 141.921,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: compilation",
            "value": 120.505,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds\npasses tracing=11.1 ssaCreation=1.89 irGeneration=1.67 irPasses.noThrowInference=0.0144 irPasses.exceptionRegionPreparation=0.0924 asmjit.compile=7.14 mlir.loweringFromIR=12.4 mlir.pipeline=24.1 llvm.optimizerBuild=0.0124 jit.compile=57.5 backend=2.45 other=1.64"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: execution",
            "value": 93.076,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: compilation",
            "value": 172.872,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds\npasses tracing=14.4 ssaCreation=3.38 irGeneration=2.56 irPasses.noThrowInference=0.0281 irPasses.exceptionRegionPreparation=0.162 asmjit.compile=13.2 mlir.loweringFromIR=18.2 mlir.pipeline=39.3 llvm.optimizerBuild=0.0148 jit.compile=76.3 backend=2.7 other=2.43"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: execution",
            "value": 130.59,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: compilation",
            "value": 68.474,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds\npasses tracing=5.06 ssaCreation=1.72 irGeneration=1.26 irPasses.noThrowInference=0.0111 irPasses.exceptionRegionPreparation=0.099 asmjit.compile=6 mlir.loweringFromIR=8.19 mlir.pipeline=17.9 llvm.optimizerBuild=0.00565 jit.compile=25.9 backend=1.31 other=1.18"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: execution",
            "value": 53.584,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: compilation",
            "value": 128.461,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 8 pipelines, 5 rounds\npasses tracing=5.66 ssaCreation=1.26 irGeneration=1.32 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.109 asmjit.compile=7.14 mlir.loweringFromIR=13.2 mlir.pipeline=32.3 llvm.optimizerBuild=0.0298 jit.compile=59.9 backend=5.5 other=2.06"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: execution",
            "value": 94.216,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 8 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: compilation",
            "value": 34.127,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds\npasses tracing=2.31 ssaCreation=0.603 irGeneration=0.55 irPasses.noThrowInference=0.0066 irPasses.exceptionRegionPreparation=0.0539 asmjit.compile=2.78 mlir.loweringFromIR=3.61 mlir.pipeline=7.93 llvm.optimizerBuild=0.0051 jit.compile=14.5 backend=1.16 other=0.528"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: execution",
            "value": 27.8,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: compilation",
            "value": 65.852,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 6 pipelines, 5 rounds\npasses tracing=2.39 ssaCreation=0.681 irGeneration=0.708 irPasses.noThrowInference=0.00816 irPasses.exceptionRegionPreparation=0.0928 asmjit.compile=3.87 mlir.loweringFromIR=5.96 mlir.pipeline=16.7 llvm.optimizerBuild=0.021 jit.compile=30.5 backend=3.6 other=1.23"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: execution",
            "value": 25.127,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: compilation",
            "value": 73.14,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds\npasses tracing=8.21 ssaCreation=1.48 irGeneration=1.34 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.118 asmjit.compile=7 mlir.loweringFromIR=8.47 mlir.pipeline=17 llvm.optimizerBuild=0.00597 jit.compile=27.2 backend=1.35 other=1.07"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: execution",
            "value": 55.145,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: compilation",
            "value": 48.443,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 4 pipelines, 5 rounds\npasses tracing=2.03 ssaCreation=0.604 irGeneration=0.591 irPasses.noThrowInference=0.00696 irPasses.exceptionRegionPreparation=0.0754 asmjit.compile=3.27 mlir.loweringFromIR=4.5 mlir.pipeline=11.7 llvm.optimizerBuild=0.012 jit.compile=22.5 backend=2.14 other=0.844"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: execution",
            "value": 22.256,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: compilation",
            "value": 45.632,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds\npasses tracing=3.54 ssaCreation=1.12 irGeneration=0.936 irPasses.noThrowInference=0.0091 irPasses.exceptionRegionPreparation=0.053 asmjit.compile=4.17 mlir.loweringFromIR=5.59 mlir.pipeline=11.2 llvm.optimizerBuild=0.00576 jit.compile=17.1 backend=1.25 other=0.708"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: execution",
            "value": 35.884,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: compilation",
            "value": 40.886,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds\npasses tracing=2.75 ssaCreation=0.925 irGeneration=0.798 irPasses.noThrowInference=0.00816 irPasses.exceptionRegionPreparation=0.0595 asmjit.compile=3.63 mlir.loweringFromIR=4.77 mlir.pipeline=9.6 llvm.optimizerBuild=0.00511 jit.compile=16.6 backend=1.21 other=0.597"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: execution",
            "value": 32.838,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: compilation",
            "value": 36.626,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds\npasses tracing=1.95 ssaCreation=0.705 irGeneration=0.644 irPasses.noThrowInference=0.00653 irPasses.exceptionRegionPreparation=0.053 asmjit.compile=3.39 mlir.loweringFromIR=4.21 mlir.pipeline=8.64 llvm.optimizerBuild=0.00523 jit.compile=15.1 backend=1.2 other=0.567"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: execution",
            "value": 29.52,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: compilation",
            "value": 21034.487,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds\npasses tracing=1.65e+04 ssaCreation=379 irGeneration=200 irPasses.noThrowInference=0.543 irPasses.exceptionRegionPreparation=3.13 asmjit.compile=887 mlir.loweringFromIR=1.33e+03 mlir.pipeline=701 llvm.optimizerBuild=0.0138 jit.compile=718 backend=6.28 other=283"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: execution",
            "value": 2906.797,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: compilation",
            "value": 171.217,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds\npasses tracing=9.93 ssaCreation=3.7 irGeneration=2.63 irPasses.noThrowInference=0.0218 irPasses.exceptionRegionPreparation=0.19 asmjit.compile=11.7 mlir.loweringFromIR=17.6 mlir.pipeline=40.7 llvm.optimizerBuild=0.0168 jit.compile=79.9 backend=2.39 other=2.47"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: execution",
            "value": 63.836,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: compilation",
            "value": 155.063,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 6 pipelines, 5 rounds\npasses tracing=5.14 ssaCreation=2.81 irGeneration=1.9 irPasses.noThrowInference=0.0173 irPasses.exceptionRegionPreparation=0.172 asmjit.compile=7.95 mlir.loweringFromIR=16.9 mlir.pipeline=45.5 llvm.optimizerBuild=0.023 jit.compile=68.6 backend=3.73 other=2.17"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: execution",
            "value": 73.816,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: compilation",
            "value": 96.26,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds\npasses tracing=6.14 ssaCreation=1.74 irGeneration=1.44 irPasses.noThrowInference=0.0165 irPasses.exceptionRegionPreparation=0.0672 asmjit.compile=5.42 mlir.loweringFromIR=8.61 mlir.pipeline=19 llvm.optimizerBuild=0.0125 jit.compile=50.2 backend=2.32 other=1.3"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: execution",
            "value": 77.483,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: compilation",
            "value": 159.446,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 10 pipelines, 5 rounds\npasses tracing=4.84 ssaCreation=1.59 irGeneration=1.47 irPasses.noThrowInference=0.0162 irPasses.exceptionRegionPreparation=0.159 asmjit.compile=8.02 mlir.loweringFromIR=15.4 mlir.pipeline=37.1 llvm.optimizerBuild=0.0373 jit.compile=80.1 backend=5.75 other=2.35"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: execution",
            "value": 67.251,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 10 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: compilation",
            "value": 1142.505,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=56.3 ssaCreation=24.6 irGeneration=16.8 irPasses.noThrowInference=0.142 irPasses.exceptionRegionPreparation=2.1 asmjit.compile=125 mlir.loweringFromIR=160 mlir.pipeline=357 llvm.optimizerBuild=0.0332 jit.compile=379 backend=4.78 other=16.1"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: execution",
            "value": 517.934,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: compilation",
            "value": 1161.611,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=56.7 ssaCreation=24.8 irGeneration=16.9 irPasses.noThrowInference=0.144 irPasses.exceptionRegionPreparation=2.11 asmjit.compile=124 mlir.loweringFromIR=161 mlir.pipeline=364 llvm.optimizerBuild=0.035 jit.compile=387 backend=5.22 other=16.7"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: execution",
            "value": 518.372,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: compilation",
            "value": 1125.31,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=56.5 ssaCreation=24.4 irGeneration=17.1 irPasses.noThrowInference=0.147 irPasses.exceptionRegionPreparation=2.18 asmjit.compile=122 mlir.loweringFromIR=159 mlir.pipeline=341 llvm.optimizerBuild=0.0343 jit.compile=377 backend=4.88 other=17.3"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: execution",
            "value": 518.225,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: compilation",
            "value": 660.342,
            "unit": "ms",
            "extra": "guide/guide12:1, 8 pipelines, 5 rounds\npasses tracing=34.6 ssaCreation=9.9 irGeneration=7.5 irPasses.noThrowInference=0.0804 irPasses.exceptionRegionPreparation=1.01 asmjit.compile=46.1 mlir.loweringFromIR=69.9 mlir.pipeline=196 llvm.optimizerBuild=0.0414 jit.compile=275 backend=4.83 other=8.17"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: execution",
            "value": 269.784,
            "unit": "ms",
            "extra": "guide/guide12:1, 8 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: compilation",
            "value": 678.254,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 10 pipelines, 5 rounds\npasses tracing=40.4 ssaCreation=10 irGeneration=7.04 irPasses.noThrowInference=0.0801 irPasses.exceptionRegionPreparation=1.04 asmjit.compile=45.8 mlir.loweringFromIR=70.6 mlir.pipeline=206 llvm.optimizerBuild=0.0517 jit.compile=282 backend=5.67 other=8.65"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: execution",
            "value": 218.924,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 10 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: compilation",
            "value": 173.958,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 4 pipelines, 5 rounds\npasses tracing=17.4 ssaCreation=4.64 irGeneration=3.57 irPasses.noThrowInference=0.0277 irPasses.exceptionRegionPreparation=0.214 asmjit.compile=13.5 mlir.loweringFromIR=21.1 mlir.pipeline=45.4 llvm.optimizerBuild=0.0179 jit.compile=62.4 backend=2.44 other=3.25"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: execution",
            "value": 63.458,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir suite compilation: total",
            "value": 169510.572,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation: median per pipeline",
            "value": 53.198,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: backend.totalMs",
            "value": 140820.252,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: frontend.totalMs",
            "value": 26681.671,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irGeneration.ms",
            "value": 1263.205,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 104.183,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.noThrowInference.ms",
            "value": 12.719,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.totalMs",
            "value": 119.812,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.compile.ms",
            "value": 108590.65,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: llvm.optimizerBuild.ms",
            "value": 6.161,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.loweringFromIR.ms",
            "value": 9068.268,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.pipeline.ms",
            "value": 22394.431,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: ssaCreation.ms",
            "value": 2237.532,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite compilation phase: tracing.ms",
            "value": 23023.934,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite generated code: ir.operations",
            "value": 2116757,
            "unit": "ops",
            "extra": "1044 pipelines"
          },
          {
            "name": "mlir suite execution: geometric mean per query",
            "value": 0.813,
            "unit": "ms",
            "extra": "570 queries"
          },
          {
            "name": "mlir suite execution: benchmark_small/ geometric mean",
            "value": 4.189,
            "unit": "ms",
            "extra": "31 queries"
          },
          {
            "name": "mlir suite execution: bug/ geometric mean",
            "value": 0.475,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "mlir suite execution: datatype/ geometric mean",
            "value": 0.607,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "mlir suite execution: formatter/ geometric mean",
            "value": 0.609,
            "unit": "ms",
            "extra": "58 queries"
          },
          {
            "name": "mlir suite execution: function/ geometric mean",
            "value": 0.521,
            "unit": "ms",
            "extra": "172 queries"
          },
          {
            "name": "mlir suite execution: guide/ geometric mean",
            "value": 0.701,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "mlir suite execution: inference/ geometric mean",
            "value": 0.829,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: medical/ geometric mean",
            "value": 0.812,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "mlir suite execution: operator/ geometric mean",
            "value": 0.753,
            "unit": "ms",
            "extra": "162 queries"
          },
          {
            "name": "mlir suite execution: parser/ geometric mean",
            "value": 0.637,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "mlir suite execution: regression/ geometric mean",
            "value": 0.866,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "mlir suite execution: sinks/ geometric mean",
            "value": 0.453,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "mlir suite execution: sources/ geometric mean",
            "value": 7.589,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "mlir suite execution: tuples/ geometric mean",
            "value": 0.482,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite compilation: total",
            "value": 36569.123,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation: median per pipeline",
            "value": 4.273,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: asmjit.compile.ms",
            "value": 10628.566,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: backend.totalMs",
            "value": 10630.465,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: frontend.totalMs",
            "value": 25674.993,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irGeneration.ms",
            "value": 1263.639,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 101.722,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.noThrowInference.ms",
            "value": 12.476,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.totalMs",
            "value": 116.656,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: ssaCreation.ms",
            "value": 2277.984,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: tracing.ms",
            "value": 21977.82,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite generated code: ir.operations",
            "value": 2116757,
            "unit": "ops",
            "extra": "1044 pipelines"
          },
          {
            "name": "asmjit suite execution: geometric mean per query",
            "value": 0.454,
            "unit": "ms",
            "extra": "570 queries"
          },
          {
            "name": "asmjit suite execution: benchmark_small/ geometric mean",
            "value": 4.12,
            "unit": "ms",
            "extra": "31 queries"
          },
          {
            "name": "asmjit suite execution: bug/ geometric mean",
            "value": 0.159,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "asmjit suite execution: datatype/ geometric mean",
            "value": 0.295,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "asmjit suite execution: formatter/ geometric mean",
            "value": 0.448,
            "unit": "ms",
            "extra": "58 queries"
          },
          {
            "name": "asmjit suite execution: function/ geometric mean",
            "value": 0.31,
            "unit": "ms",
            "extra": "172 queries"
          },
          {
            "name": "asmjit suite execution: guide/ geometric mean",
            "value": 0.342,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "asmjit suite execution: inference/ geometric mean",
            "value": 0.538,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: medical/ geometric mean",
            "value": 0.581,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "asmjit suite execution: operator/ geometric mean",
            "value": 0.328,
            "unit": "ms",
            "extra": "162 queries"
          },
          {
            "name": "asmjit suite execution: parser/ geometric mean",
            "value": 0.256,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "asmjit suite execution: regression/ geometric mean",
            "value": 0.515,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "asmjit suite execution: sinks/ geometric mean",
            "value": 0.237,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "asmjit suite execution: sources/ geometric mean",
            "value": 4.443,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "asmjit suite execution: tuples/ geometric mean",
            "value": 0.259,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite compilation: total",
            "value": 30598.487,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation: median per pipeline",
            "value": 3.746,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: backend.totalMs",
            "value": 4445.506,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: frontend.totalMs",
            "value": 25895.115,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irGeneration.ms",
            "value": 1272.212,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 103.418,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.noThrowInference.ms",
            "value": 13.403,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.totalMs",
            "value": 119.388,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: ssaCreation.ms",
            "value": 2255.202,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite compilation phase: tracing.ms",
            "value": 22207.596,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite generated code: ir.operations",
            "value": 2116757,
            "unit": "ops",
            "extra": "1044 pipelines"
          },
          {
            "name": "tbc suite execution: geometric mean per query",
            "value": 0.552,
            "unit": "ms",
            "extra": "570 queries"
          },
          {
            "name": "tbc suite execution: benchmark_small/ geometric mean",
            "value": 10.511,
            "unit": "ms",
            "extra": "31 queries"
          },
          {
            "name": "tbc suite execution: bug/ geometric mean",
            "value": 0.199,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "tbc suite execution: datatype/ geometric mean",
            "value": 0.316,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "tbc suite execution: formatter/ geometric mean",
            "value": 0.542,
            "unit": "ms",
            "extra": "58 queries"
          },
          {
            "name": "tbc suite execution: function/ geometric mean",
            "value": 0.326,
            "unit": "ms",
            "extra": "172 queries"
          },
          {
            "name": "tbc suite execution: guide/ geometric mean",
            "value": 0.406,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "tbc suite execution: inference/ geometric mean",
            "value": 0.564,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: medical/ geometric mean",
            "value": 0.868,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "tbc suite execution: operator/ geometric mean",
            "value": 0.413,
            "unit": "ms",
            "extra": "162 queries"
          },
          {
            "name": "tbc suite execution: parser/ geometric mean",
            "value": 0.279,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "tbc suite execution: regression/ geometric mean",
            "value": 0.613,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "tbc suite execution: sinks/ geometric mean",
            "value": 0.22,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "tbc suite execution: sources/ geometric mean",
            "value": 4.795,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "tbc suite execution: tuples/ geometric mean",
            "value": 0.323,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite compilation: total",
            "value": 322761.321,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation: median per pipeline",
            "value": 180.982,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: backend.totalMs",
            "value": 297132.044,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.compile.ms",
            "value": 294664.832,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.loweringFromIR.ms",
            "value": 2464.691,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: frontend.totalMs",
            "value": 25378.686,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irGeneration.ms",
            "value": 1228.256,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 94.735,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.noThrowInference.ms",
            "value": 11.379,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.totalMs",
            "value": 109.065,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: ssaCreation.ms",
            "value": 2057.928,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite compilation phase: tracing.ms",
            "value": 21947.439,
            "unit": "ms",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite generated code: ir.operations",
            "value": 2116757,
            "unit": "ops",
            "extra": "1044 pipelines"
          },
          {
            "name": "cpp suite execution: geometric mean per query",
            "value": 0.74,
            "unit": "ms",
            "extra": "570 queries"
          },
          {
            "name": "cpp suite execution: benchmark_small/ geometric mean",
            "value": 6.605,
            "unit": "ms",
            "extra": "31 queries"
          },
          {
            "name": "cpp suite execution: bug/ geometric mean",
            "value": 0.405,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "cpp suite execution: datatype/ geometric mean",
            "value": 0.532,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "cpp suite execution: formatter/ geometric mean",
            "value": 0.593,
            "unit": "ms",
            "extra": "58 queries"
          },
          {
            "name": "cpp suite execution: function/ geometric mean",
            "value": 0.476,
            "unit": "ms",
            "extra": "172 queries"
          },
          {
            "name": "cpp suite execution: guide/ geometric mean",
            "value": 0.573,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "cpp suite execution: inference/ geometric mean",
            "value": 0.674,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: medical/ geometric mean",
            "value": 0.807,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "cpp suite execution: operator/ geometric mean",
            "value": 0.618,
            "unit": "ms",
            "extra": "162 queries"
          },
          {
            "name": "cpp suite execution: parser/ geometric mean",
            "value": 0.502,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "cpp suite execution: regression/ geometric mean",
            "value": 0.797,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "cpp suite execution: sinks/ geometric mean",
            "value": 0.36,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "cpp suite execution: sources/ geometric mean",
            "value": 6.793,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "cpp suite execution: tuples/ geometric mean",
            "value": 0.438,
            "unit": "ms",
            "extra": "4 queries"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "name": "Philipp Grulich",
            "username": "PhilippGrulich",
            "email": "philippgrulich@hotmail.de"
          },
          "committer": {
            "name": "GitHub",
            "username": "web-flow",
            "email": "noreply@github.com"
          },
          "id": "fbab708e92efc884974f2231e80dea41dc38084b",
          "message": "Fix the NebulaStream job: fmt include, ambiguous memcmp, untimed benchmark queries (#563)",
          "timestamp": "2026-12-11T16:29:00Z",
          "url": "https://github.com/nebulastream/nautilus/commit/fbab708e92efc884974f2231e80dea41dc38084b"
        },
        "date": 1797049981575,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "mlir query nexmark scan: compilation",
            "value": 74.779,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.49 irGeneration=1.29 irPasses.noThrowInference=0.00531 irPasses.exceptionRegionPreparation=0.0238 mlir.loweringFromIR=3.01 mlir.pipeline=9.09 jit.codegen=38.9 jit.compile=56.1 other=0.736"
          },
          {
            "name": "mlir query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q1 map: compilation",
            "value": 41.799,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.88 irGeneration=0.48 irPasses.exceptionRegionPreparation=0.018 mlir.loweringFromIR=1.87 mlir.pipeline=5.57 jit.codegen=20 jit.compile=30.4 other=0.501"
          },
          {
            "name": "mlir query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q2 filter: compilation",
            "value": 74.625,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.14 irGeneration=1.4 irPasses.noThrowInference=0.00572 irPasses.exceptionRegionPreparation=0.0244 mlir.loweringFromIR=3.08 mlir.pipeline=9.53 jit.codegen=37.8 jit.compile=55.1 other=0.657"
          },
          {
            "name": "mlir query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 637.024,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=27.2 irGeneration=12.3 irPasses.noThrowInference=0.0454 irPasses.exceptionRegionPreparation=0.432 mlir.loweringFromIR=24.3 mlir.pipeline=105 llvm.optimizerBuild=0.0202 jit.codegen=274 jit.compile=459 other=4.76"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: compilation",
            "value": 1163.883,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=78.9 irGeneration=44.3 irPasses.noThrowInference=0.136 irPasses.exceptionRegionPreparation=0.898 mlir.loweringFromIR=51.3 mlir.pipeline=234 llvm.optimizerBuild=0.0157 jit.codegen=461 jit.compile=741 other=9.38"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1039.307,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=67.8 irGeneration=37.1 irPasses.noThrowInference=0.131 irPasses.exceptionRegionPreparation=0.904 mlir.loweringFromIR=46.8 mlir.pipeline=212 llvm.optimizerBuild=0.0136 jit.codegen=415 jit.compile=665 other=8.16"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb filter group sum: compilation",
            "value": 130.282,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.35 irGeneration=1.64 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.0294 mlir.loweringFromIR=3.87 mlir.pipeline=13.2 llvm.optimizerBuild=0.00612 jit.codegen=60.1 jit.compile=101 other=1.2"
          },
          {
            "name": "mlir query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb varsized filter group count: compilation",
            "value": 129.171,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.61 irGeneration=2.1 irPasses.noThrowInference=0.00971 irPasses.exceptionRegionPreparation=0.0284 mlir.loweringFromIR=3.66 mlir.pipeline=12.9 llvm.optimizerBuild=0.00578 jit.codegen=59.3 jit.compile=99.3 other=1.1"
          },
          {
            "name": "mlir query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group avg: compilation",
            "value": 166.588,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=2.84 irPasses.noThrowInference=0.0133 irPasses.exceptionRegionPreparation=0.0416 mlir.loweringFromIR=5.66 mlir.pipeline=18.5 llvm.optimizerBuild=0.00626 jit.codegen=72.7 jit.compile=125 other=1.42"
          },
          {
            "name": "mlir query lrb sliding group avg: execution",
            "value": 37,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group count: compilation",
            "value": 165.696,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.1 irGeneration=2.33 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0366 mlir.loweringFromIR=4.79 mlir.pipeline=15.7 llvm.optimizerBuild=0.00586 jit.codegen=73.8 jit.compile=129 other=1.3"
          },
          {
            "name": "mlir query lrb sliding group count: execution",
            "value": 26,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: compilation",
            "value": 133.789,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.95 irGeneration=1.59 irPasses.noThrowInference=0.01 irPasses.exceptionRegionPreparation=0.029 mlir.loweringFromIR=3.97 mlir.pipeline=13.6 llvm.optimizerBuild=0.00621 jit.codegen=62.1 jit.compile=103 other=1.27"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: compilation",
            "value": 187.745,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=2.93 irPasses.noThrowInference=0.0155 irPasses.exceptionRegionPreparation=0.0483 mlir.loweringFromIR=6.69 mlir.pipeline=22.4 llvm.optimizerBuild=0.00665 jit.codegen=87.7 jit.compile=141 other=1.54"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs range filter: compilation",
            "value": 74.929,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.98 irGeneration=1.43 irPasses.noThrowInference=0.00561 irPasses.exceptionRegionPreparation=0.026 mlir.loweringFromIR=3.01 mlir.pipeline=9.38 jit.codegen=38 jit.compile=55 other=0.706"
          },
          {
            "name": "mlir query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs union: compilation",
            "value": 92.273,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.13 irGeneration=0.878 irPasses.noThrowInference=0.00873 irPasses.exceptionRegionPreparation=0.0398 mlir.loweringFromIR=3.16 mlir.pipeline=11.5 llvm.optimizerBuild=0.00785 jit.codegen=44.8 jit.compile=70.3 other=1.35"
          },
          {
            "name": "mlir query debs union: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query wide arithmetic expression: compilation",
            "value": 45.874,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.05 irGeneration=0.601 irPasses.exceptionRegionPreparation=0.0214 mlir.loweringFromIR=1.87 mlir.pipeline=5.28 jit.codegen=23.5 jit.compile=34.9 other=0.475"
          },
          {
            "name": "mlir query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested maps: compilation",
            "value": 52.324,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.72 irGeneration=0.703 irPasses.exceptionRegionPreparation=0.018 mlir.loweringFromIR=2.15 mlir.pipeline=6.08 jit.codegen=26.6 jit.compile=39.3 other=0.612"
          },
          {
            "name": "mlir query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query round all integer widths: compilation",
            "value": 88.338,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.34 irGeneration=1.34 irPasses.noThrowInference=0.0065 irPasses.exceptionRegionPreparation=0.0301 mlir.loweringFromIR=3.7 mlir.pipeline=11.1 jit.codegen=43.9 jit.compile=64.2 other=0.686"
          },
          {
            "name": "mlir query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query string concat: compilation",
            "value": 64.893,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.45 irGeneration=1.09 irPasses.noThrowInference=0.0053 irPasses.exceptionRegionPreparation=0.0269 mlir.loweringFromIR=2.78 mlir.pipeline=8.48 jit.codegen=33.1 jit.compile=47.7 other=0.61"
          },
          {
            "name": "mlir query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query filter on string concat: compilation",
            "value": 55.5,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.88 irGeneration=1.03 irPasses.exceptionRegionPreparation=0.0187 mlir.loweringFromIR=2.37 mlir.pipeline=6.89 jit.codegen=27.6 jit.compile=40.8 other=0.561"
          },
          {
            "name": "mlir query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query varsized in list filter: compilation",
            "value": 50.872,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.33 irGeneration=0.745 irPasses.exceptionRegionPreparation=0.02 mlir.loweringFromIR=2.12 mlir.pipeline=5.99 jit.codegen=25.5 jit.compile=38.4 other=0.503"
          },
          {
            "name": "mlir query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested json scan: compilation",
            "value": 52.571,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.79 irGeneration=0.686 irPasses.exceptionRegionPreparation=0.019 mlir.loweringFromIR=2.12 mlir.pipeline=5.71 jit.codegen=28.7 jit.compile=40.9 other=0.544"
          },
          {
            "name": "mlir query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query widest schema scan: compilation",
            "value": 16409.833,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=1.97e+03 irPasses.noThrowInference=0.479 irPasses.exceptionRegionPreparation=1.11 mlir.loweringFromIR=106 mlir.pipeline=488 llvm.optimizerBuild=0.00902 jit.codegen=2.43e+03 jit.compile=3.04e+03 other=21.5"
          },
          {
            "name": "mlir query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "mlir query tumbling all aggregates: compilation",
            "value": 196.341,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.97 irGeneration=3.08 irPasses.noThrowInference=0.0146 irPasses.exceptionRegionPreparation=0.083 mlir.loweringFromIR=5.91 mlir.pipeline=20.2 llvm.optimizerBuild=0.00729 jit.codegen=101 jit.compile=156 other=1.48"
          },
          {
            "name": "mlir query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling median of expression: compilation",
            "value": 173.364,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=5.97 irGeneration=2.38 irPasses.noThrowInference=0.0119 irPasses.exceptionRegionPreparation=0.0746 mlir.loweringFromIR=4.82 mlir.pipeline=16.7 llvm.optimizerBuild=0.00583 jit.codegen=91.5 jit.compile=141 other=1.25"
          },
          {
            "name": "mlir query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding group count: compilation",
            "value": 111.083,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.12 irGeneration=1.4 irPasses.noThrowInference=0.00868 irPasses.exceptionRegionPreparation=0.0258 mlir.loweringFromIR=3.23 mlir.pipeline=10.7 llvm.optimizerBuild=0.00592 jit.codegen=53.1 jit.compile=88.5 other=0.952"
          },
          {
            "name": "mlir query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query aggregation of union: compilation",
            "value": 120.837,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.72 irGeneration=1.01 irPasses.noThrowInference=0.00937 irPasses.exceptionRegionPreparation=0.0434 mlir.loweringFromIR=3.3 mlir.pipeline=11.9 llvm.optimizerBuild=0.0108 jit.codegen=59 jit.compile=97.7 other=1.56"
          },
          {
            "name": "mlir query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling left outer join: compilation",
            "value": 872.767,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.7 irGeneration=18.5 irPasses.noThrowInference=0.0643 irPasses.exceptionRegionPreparation=0.602 mlir.loweringFromIR=34 mlir.pipeline=147 llvm.optimizerBuild=0.0126 jit.codegen=393 jit.compile=628 other=5.39"
          },
          {
            "name": "mlir query tumbling left outer join: execution",
            "value": 15,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling full outer join: compilation",
            "value": 869.641,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.3 irGeneration=18.6 irPasses.noThrowInference=0.0658 irPasses.exceptionRegionPreparation=0.622 mlir.loweringFromIR=34.1 mlir.pipeline=147 llvm.optimizerBuild=0.0118 jit.codegen=390 jit.compile=625 other=5.4"
          },
          {
            "name": "mlir query tumbling full outer join: execution",
            "value": 16,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding right outer join: compilation",
            "value": 872.056,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.3 irGeneration=18.5 irPasses.noThrowInference=0.0626 irPasses.exceptionRegionPreparation=0.627 mlir.loweringFromIR=33.3 mlir.pipeline=145 llvm.optimizerBuild=0.0127 jit.codegen=395 jit.compile=629 other=5.19"
          },
          {
            "name": "mlir query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding inner join: compilation",
            "value": 548.104,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=24.7 irGeneration=8.7 irPasses.noThrowInference=0.0428 irPasses.exceptionRegionPreparation=0.422 mlir.loweringFromIR=22.8 mlir.pipeline=95 llvm.optimizerBuild=0.0123 jit.codegen=230 jit.compile=392 other=3.83"
          },
          {
            "name": "mlir query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested join quoted identifiers: compilation",
            "value": 514.053,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23 irGeneration=8.25 irPasses.noThrowInference=0.0385 irPasses.exceptionRegionPreparation=0.427 mlir.loweringFromIR=20.7 mlir.pipeline=87.4 llvm.optimizerBuild=0.0112 jit.codegen=213 jit.compile=369 other=3.45"
          },
          {
            "name": "mlir query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query medical cast filter: compilation",
            "value": 212.577,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.9 irGeneration=9.2 irPasses.noThrowInference=0.0232 irPasses.exceptionRegionPreparation=0.0885 mlir.loweringFromIR=9.31 mlir.pipeline=37.1 jit.codegen=79.4 jit.compile=118 other=1.62"
          },
          {
            "name": "mlir query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark scan: compilation",
            "value": 8.557,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.56 irGeneration=1.35 irPasses.noThrowInference=0.00556 irPasses.exceptionRegionPreparation=0.0235 asmjit.compile=3.4 backend=0.0418 other=0.134"
          },
          {
            "name": "asmjit query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q1 map: compilation",
            "value": 4.227,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.89 irGeneration=0.456 irPasses.exceptionRegionPreparation=0.0177 asmjit.compile=1.71 backend=0.0548 other=0.108"
          },
          {
            "name": "asmjit query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q2 filter: compilation",
            "value": 9.348,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.31 irGeneration=1.44 irPasses.noThrowInference=0.00601 irPasses.exceptionRegionPreparation=0.0242 asmjit.compile=3.49 backend=0.0425 other=0.151"
          },
          {
            "name": "asmjit query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: compilation",
            "value": 70.973,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=26.8 irGeneration=11.9 irPasses.noThrowInference=0.0455 irPasses.exceptionRegionPreparation=0.444 asmjit.compile=31.1 backend=0.0701 other=0.668"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: compilation",
            "value": 281.453,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=80 irGeneration=47.3 irPasses.noThrowInference=0.184 irPasses.exceptionRegionPreparation=0.97 asmjit.compile=154 backend=0.0855 other=1.98"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: compilation",
            "value": 229.889,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=68.7 irGeneration=37.7 irPasses.noThrowInference=0.125 irPasses.exceptionRegionPreparation=0.9 asmjit.compile=121 backend=0.0737 other=1.57"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb filter group sum: compilation",
            "value": 14.519,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=7.95 irGeneration=1.82 irPasses.noThrowInference=0.0105 irPasses.exceptionRegionPreparation=0.0283 asmjit.compile=4.33 backend=0.0433 other=0.175"
          },
          {
            "name": "asmjit query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb varsized filter group count: compilation",
            "value": 15.38,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.31 irGeneration=2.35 irPasses.noThrowInference=0.00967 irPasses.exceptionRegionPreparation=0.0287 asmjit.compile=4.2 backend=0.043 other=0.192"
          },
          {
            "name": "asmjit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group avg: compilation",
            "value": 21.238,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.2 irGeneration=3.15 irPasses.noThrowInference=0.0131 irPasses.exceptionRegionPreparation=0.0407 asmjit.compile=6.5 backend=0.0481 other=0.212"
          },
          {
            "name": "asmjit query lrb sliding group avg: execution",
            "value": 51,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group count: compilation",
            "value": 18.976,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.1 irGeneration=2.44 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0357 asmjit.compile=5.13 backend=0.0439 other=0.195"
          },
          {
            "name": "asmjit query lrb sliding group count: execution",
            "value": 33,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: compilation",
            "value": 15.3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.53 irGeneration=1.81 irPasses.noThrowInference=0.01 irPasses.exceptionRegionPreparation=0.0294 asmjit.compile=4.71 backend=0.0446 other=0.178"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: compilation",
            "value": 23.012,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=3.16 irPasses.noThrowInference=0.0161 irPasses.exceptionRegionPreparation=0.0483 asmjit.compile=8.06 backend=0.0431 other=0.231"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs range filter: compilation",
            "value": 9.151,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4 irGeneration=1.5 irPasses.noThrowInference=0.00573 irPasses.exceptionRegionPreparation=0.0264 asmjit.compile=3.43 backend=0.0436 other=0.139"
          },
          {
            "name": "asmjit query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs union: compilation",
            "value": 7.331,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.14 irGeneration=0.921 irPasses.noThrowInference=0.00753 irPasses.exceptionRegionPreparation=0.0395 asmjit.compile=3 backend=0.0449 other=0.186"
          },
          {
            "name": "asmjit query debs union: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query wide arithmetic expression: compilation",
            "value": 4.666,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.07 irGeneration=0.604 irPasses.exceptionRegionPreparation=0.0208 asmjit.compile=1.73 backend=0.0419 other=0.112"
          },
          {
            "name": "asmjit query nested maps: compilation",
            "value": 5.939,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.85 irGeneration=0.684 irPasses.exceptionRegionPreparation=0.018 asmjit.compile=2.21 backend=0.0434 other=0.122"
          },
          {
            "name": "asmjit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query round all integer widths: compilation",
            "value": 11.877,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.17 irGeneration=1.36 irPasses.noThrowInference=0.00648 irPasses.exceptionRegionPreparation=0.0303 asmjit.compile=4.11 backend=0.0456 other=0.148"
          },
          {
            "name": "asmjit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query string concat: compilation",
            "value": 8.109,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.78 irGeneration=1.14 irPasses.noThrowInference=0.00539 irPasses.exceptionRegionPreparation=0.0267 asmjit.compile=2.95 backend=0.0423 other=0.127"
          },
          {
            "name": "asmjit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query filter on string concat: compilation",
            "value": 6.663,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.91 irGeneration=1.05 irPasses.exceptionRegionPreparation=0.0207 asmjit.compile=2.53 backend=0.0418 other=0.126"
          },
          {
            "name": "asmjit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query varsized in list filter: compilation",
            "value": 5.535,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.44 irGeneration=0.739 irPasses.exceptionRegionPreparation=0.0204 asmjit.compile=2.17 backend=0.0421 other=0.115"
          },
          {
            "name": "asmjit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested json scan: compilation",
            "value": 4.698,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.72 irGeneration=0.654 irPasses.exceptionRegionPreparation=0.0186 asmjit.compile=2.11 backend=0.0417 other=0.113"
          },
          {
            "name": "asmjit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query widest schema scan: compilation",
            "value": 14018.212,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.09e+04 irGeneration=2.57e+03 irPasses.noThrowInference=0.504 irPasses.exceptionRegionPreparation=0.991 asmjit.compile=551 backend=0.0878 other=4.09"
          },
          {
            "name": "asmjit query widest schema scan: execution",
            "value": 32,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "asmjit query tumbling all aggregates: compilation",
            "value": 18.878,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.9 irGeneration=3.24 irPasses.noThrowInference=0.0141 irPasses.exceptionRegionPreparation=0.0834 asmjit.compile=7.33 backend=0.0461 other=0.224"
          },
          {
            "name": "asmjit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling median of expression: compilation",
            "value": 14.642,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.12 irGeneration=2.51 irPasses.noThrowInference=0.0115 irPasses.exceptionRegionPreparation=0.0722 asmjit.compile=5.61 backend=0.0422 other=0.212"
          },
          {
            "name": "asmjit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding group count: compilation",
            "value": 10.275,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=4.86 irGeneration=1.66 irPasses.noThrowInference=0.00844 irPasses.exceptionRegionPreparation=0.0246 asmjit.compile=3.5 backend=0.0443 other=0.163"
          },
          {
            "name": "asmjit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query aggregation of union: compilation",
            "value": 7.141,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.63 irGeneration=1.06 irPasses.noThrowInference=0.00874 irPasses.exceptionRegionPreparation=0.0421 asmjit.compile=3.16 backend=0.0507 other=0.211"
          },
          {
            "name": "asmjit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling left outer join: compilation",
            "value": 119.6,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37 irGeneration=18.3 irPasses.noThrowInference=0.0639 irPasses.exceptionRegionPreparation=0.606 asmjit.compile=63.1 backend=0.0618 other=0.885"
          },
          {
            "name": "asmjit query tumbling left outer join: execution",
            "value": 18,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling full outer join: compilation",
            "value": 121.907,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.2 irGeneration=18.3 irPasses.noThrowInference=0.0637 irPasses.exceptionRegionPreparation=0.598 asmjit.compile=64.6 backend=0.0638 other=0.881"
          },
          {
            "name": "asmjit query tumbling full outer join: execution",
            "value": 20,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding right outer join: compilation",
            "value": 120.726,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37 irGeneration=18.5 irPasses.noThrowInference=0.0627 irPasses.exceptionRegionPreparation=0.615 asmjit.compile=63 backend=0.0615 other=0.864"
          },
          {
            "name": "asmjit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding inner join: compilation",
            "value": 60.144,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=24.1 irGeneration=8.52 irPasses.noThrowInference=0.0407 irPasses.exceptionRegionPreparation=0.427 asmjit.compile=26.1 backend=0.052 other=0.569"
          },
          {
            "name": "asmjit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested join quoted identifiers: compilation",
            "value": 56.706,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=22.5 irGeneration=7.99 irPasses.noThrowInference=0.037 irPasses.exceptionRegionPreparation=0.398 asmjit.compile=25.3 backend=0.0516 other=0.537"
          },
          {
            "name": "asmjit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query medical cast filter: compilation",
            "value": 67.342,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=37.1 irGeneration=9.2 irPasses.noThrowInference=0.0207 irPasses.exceptionRegionPreparation=0.0918 asmjit.compile=20.5 backend=0.062 other=0.341"
          },
          {
            "name": "asmjit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark scan: compilation",
            "value": 5.597,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.32 irGeneration=1.25 irPasses.noThrowInference=0.00549 irPasses.exceptionRegionPreparation=0.0237 backend=0.844 other=0.126"
          },
          {
            "name": "bc query nexmark scan: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q1 map: compilation",
            "value": 3.035,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.94 irGeneration=0.456 irPasses.exceptionRegionPreparation=0.0177 backend=0.449 other=0.11"
          },
          {
            "name": "bc query nexmark q1 map: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: compilation",
            "value": 50.996,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=29.3 irGeneration=13.2 irPasses.noThrowInference=0.0478 irPasses.exceptionRegionPreparation=0.469 backend=7.25 other=0.728"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: execution",
            "value": 36,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join: compilation",
            "value": 143.393,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=80.6 irGeneration=45.2 irPasses.noThrowInference=0.149 irPasses.exceptionRegionPreparation=0.907 backend=15.8 other=1.54"
          },
          {
            "name": "bc query nexmark q8 tumbling join: execution",
            "value": 35,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: compilation",
            "value": 123.242,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=68.9 irGeneration=37.5 irPasses.noThrowInference=0.124 irPasses.exceptionRegionPreparation=0.875 backend=14.5 other=1.49"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: execution",
            "value": 9,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query lrb sliding group count: compilation",
            "value": 16.285,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=2.5 irPasses.noThrowInference=0.0116 irPasses.exceptionRegionPreparation=0.0355 backend=1.87 other=0.187"
          },
          {
            "name": "bc query lrb sliding group count: execution",
            "value": 233,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: compilation",
            "value": 17.969,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=12.1 irGeneration=3.21 irPasses.noThrowInference=0.0151 irPasses.exceptionRegionPreparation=0.0478 backend=2.45 other=0.198"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query debs union: compilation",
            "value": 5.691,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.5 irGeneration=1.07 irPasses.noThrowInference=0.00772 irPasses.exceptionRegionPreparation=0.0391 backend=0.921 other=0.181"
          },
          {
            "name": "bc query debs union: execution",
            "value": 17,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query wide arithmetic expression: compilation",
            "value": 3.427,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.18 irGeneration=0.601 irPasses.exceptionRegionPreparation=0.0212 backend=0.466 other=0.108"
          },
          {
            "name": "bc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested maps: compilation",
            "value": 4.126,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.67 irGeneration=0.714 irPasses.exceptionRegionPreparation=0.018 backend=0.584 other=0.12"
          },
          {
            "name": "bc query round all integer widths: compilation",
            "value": 8.874,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.3 irGeneration=1.36 irPasses.noThrowInference=0.0066 irPasses.exceptionRegionPreparation=0.0303 backend=1.02 other=0.141"
          },
          {
            "name": "bc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query string concat: compilation",
            "value": 5.461,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.46 irGeneration=1.08 irPasses.noThrowInference=0.00558 irPasses.exceptionRegionPreparation=0.0265 backend=0.761 other=0.126"
          },
          {
            "name": "bc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested json scan: compilation",
            "value": 3.007,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.68 irGeneration=0.673 irPasses.exceptionRegionPreparation=0.0191 backend=0.511 other=0.113"
          },
          {
            "name": "bc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding group count: compilation",
            "value": 8.284,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.21 irGeneration=1.71 irPasses.noThrowInference=0.00861 irPasses.exceptionRegionPreparation=0.0244 backend=1.19 other=0.171"
          },
          {
            "name": "bc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query aggregation of union: compilation",
            "value": 5.49,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.03 irGeneration=1.27 irPasses.noThrowInference=0.00942 irPasses.exceptionRegionPreparation=0.0425 backend=1.01 other=0.224"
          },
          {
            "name": "bc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling left outer join: compilation",
            "value": 68.588,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.3 irGeneration=19.1 irPasses.noThrowInference=0.0638 irPasses.exceptionRegionPreparation=0.633 backend=9.75 other=0.798"
          },
          {
            "name": "bc query tumbling left outer join: execution",
            "value": 92,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling full outer join: compilation",
            "value": 70.085,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.7 irGeneration=19.4 irPasses.noThrowInference=0.0628 irPasses.exceptionRegionPreparation=0.607 backend=9.83 other=0.797"
          },
          {
            "name": "bc query tumbling full outer join: execution",
            "value": 106,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding right outer join: compilation",
            "value": 70.157,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.8 irGeneration=19.9 irPasses.noThrowInference=0.0735 irPasses.exceptionRegionPreparation=0.627 backend=9.8 other=0.996"
          },
          {
            "name": "bc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding inner join: compilation",
            "value": 43.01,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=25.8 irGeneration=9.67 irPasses.noThrowInference=0.0402 irPasses.exceptionRegionPreparation=0.43 backend=6.66 other=0.535"
          },
          {
            "name": "bc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested join quoted identifiers: compilation",
            "value": 40.371,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=24.2 irGeneration=8.96 irPasses.noThrowInference=0.0395 irPasses.exceptionRegionPreparation=0.41 backend=6.23 other=0.53"
          },
          {
            "name": "bc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark scan: compilation",
            "value": 5.991,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.5 irGeneration=1.32 irPasses.noThrowInference=0.00546 irPasses.exceptionRegionPreparation=0.0233 backend=0.995 other=0.135"
          },
          {
            "name": "tbc query nexmark scan: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q1 map: compilation",
            "value": 3.06,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.9 irGeneration=0.48 irPasses.exceptionRegionPreparation=0.0177 backend=0.526 other=0.106"
          },
          {
            "name": "tbc query nexmark q1 map: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q2 filter: compilation",
            "value": 6.644,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.02 irGeneration=1.41 irPasses.noThrowInference=0.00595 irPasses.exceptionRegionPreparation=0.0243 backend=1.03 other=0.138"
          },
          {
            "name": "tbc query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: compilation",
            "value": 52.411,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=29.4 irGeneration=13.3 irPasses.noThrowInference=0.0461 irPasses.exceptionRegionPreparation=0.456 backend=8.59 other=0.63"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: compilation",
            "value": 146.268,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=80.8 irGeneration=44.2 irPasses.noThrowInference=0.163 irPasses.exceptionRegionPreparation=0.926 backend=18.6 other=1.67"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: execution",
            "value": 25,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: compilation",
            "value": 127.463,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=69.8 irGeneration=38.4 irPasses.noThrowInference=0.131 irPasses.exceptionRegionPreparation=0.904 backend=16.9 other=1.48"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb filter group sum: compilation",
            "value": 12.033,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.26 irGeneration=1.84 irPasses.noThrowInference=0.00981 irPasses.exceptionRegionPreparation=0.0277 backend=1.73 other=0.176"
          },
          {
            "name": "tbc query ysb filter group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb varsized filter group count: compilation",
            "value": 12.783,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.46 irGeneration=2.4 irPasses.noThrowInference=0.00923 irPasses.exceptionRegionPreparation=0.0281 backend=1.68 other=0.181"
          },
          {
            "name": "tbc query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group avg: compilation",
            "value": 17.697,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.7 irGeneration=3.09 irPasses.noThrowInference=0.013 irPasses.exceptionRegionPreparation=0.0439 backend=2.49 other=0.201"
          },
          {
            "name": "tbc query lrb sliding group avg: execution",
            "value": 250,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group count: compilation",
            "value": 16.41,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=2.53 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0361 backend=2.23 other=0.18"
          },
          {
            "name": "tbc query lrb sliding group count: execution",
            "value": 145,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: compilation",
            "value": 12.585,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.7 irGeneration=1.88 irPasses.noThrowInference=0.00985 irPasses.exceptionRegionPreparation=0.0282 backend=1.77 other=0.177"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: compilation",
            "value": 18.424,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=12 irGeneration=3.14 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.0475 backend=3 other=0.2"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs range filter: compilation",
            "value": 6.954,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4.19 irGeneration=1.5 irPasses.noThrowInference=0.00579 irPasses.exceptionRegionPreparation=0.0265 backend=1.04 other=0.136"
          },
          {
            "name": "tbc query debs range filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs union: compilation",
            "value": 5.768,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.35 irGeneration=1.03 irPasses.noThrowInference=0.00736 irPasses.exceptionRegionPreparation=0.0381 backend=1.1 other=0.182"
          },
          {
            "name": "tbc query debs union: execution",
            "value": 12,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query wide arithmetic expression: compilation",
            "value": 3.352,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.05 irGeneration=0.605 irPasses.exceptionRegionPreparation=0.0208 backend=0.542 other=0.111"
          },
          {
            "name": "tbc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested maps: compilation",
            "value": 4.202,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.65 irGeneration=0.69 irPasses.exceptionRegionPreparation=0.0177 backend=0.67 other=0.116"
          },
          {
            "name": "tbc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query round all integer widths: compilation",
            "value": 8.944,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.25 irGeneration=1.35 irPasses.noThrowInference=0.00646 irPasses.exceptionRegionPreparation=0.0303 backend=1.17 other=0.138"
          },
          {
            "name": "tbc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query string concat: compilation",
            "value": 5.589,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.42 irGeneration=1.09 irPasses.noThrowInference=0.00539 irPasses.exceptionRegionPreparation=0.0268 backend=0.896 other=0.123"
          },
          {
            "name": "tbc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query filter on string concat: compilation",
            "value": 4.923,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.93 irGeneration=1.05 irPasses.exceptionRegionPreparation=0.0185 backend=0.804 other=0.123"
          },
          {
            "name": "tbc query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query varsized in list filter: compilation",
            "value": 3.918,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.35 irGeneration=0.741 irPasses.exceptionRegionPreparation=0.0199 backend=0.663 other=0.116"
          },
          {
            "name": "tbc query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested json scan: compilation",
            "value": 3.1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.7 irGeneration=0.657 irPasses.exceptionRegionPreparation=0.0191 backend=0.585 other=0.107"
          },
          {
            "name": "tbc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query widest schema scan: compilation",
            "value": 13372.16,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=2.48e+03 irPasses.noThrowInference=0.489 irPasses.exceptionRegionPreparation=1.24 backend=46.8 other=4.34"
          },
          {
            "name": "tbc query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc query tumbling all aggregates: compilation",
            "value": 14.402,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.36 irGeneration=3.36 irPasses.noThrowInference=0.0146 irPasses.exceptionRegionPreparation=0.0828 backend=2.42 other=0.211"
          },
          {
            "name": "tbc query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling median of expression: compilation",
            "value": 10.94,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.34 irGeneration=2.56 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.075 backend=1.8 other=0.211"
          },
          {
            "name": "tbc query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding group count: compilation",
            "value": 8.704,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.32 irGeneration=1.69 irPasses.noThrowInference=0.00872 irPasses.exceptionRegionPreparation=0.025 backend=1.46 other=0.16"
          },
          {
            "name": "tbc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query aggregation of union: compilation",
            "value": 5.754,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.07 irGeneration=1.26 irPasses.noThrowInference=0.00949 irPasses.exceptionRegionPreparation=0.0427 backend=1.17 other=0.208"
          },
          {
            "name": "tbc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling left outer join: compilation",
            "value": 73.944,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=39.1 irGeneration=21.2 irPasses.noThrowInference=0.101 irPasses.exceptionRegionPreparation=0.664 backend=11.7 other=1.23"
          },
          {
            "name": "tbc query tumbling left outer join: execution",
            "value": 69,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling full outer join: compilation",
            "value": 70.967,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.5 irGeneration=19.5 irPasses.noThrowInference=0.068 irPasses.exceptionRegionPreparation=0.62 backend=11.6 other=0.785"
          },
          {
            "name": "tbc query tumbling full outer join: execution",
            "value": 78,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding right outer join: compilation",
            "value": 72.495,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=39.5 irGeneration=20.8 irPasses.noThrowInference=0.0738 irPasses.exceptionRegionPreparation=0.643 backend=11.6 other=0.98"
          },
          {
            "name": "tbc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding inner join: compilation",
            "value": 44.508,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=26.1 irGeneration=9.59 irPasses.noThrowInference=0.0417 irPasses.exceptionRegionPreparation=0.448 backend=7.83 other=0.529"
          },
          {
            "name": "tbc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested join quoted identifiers: compilation",
            "value": 41.552,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=24.4 irGeneration=8.86 irPasses.noThrowInference=0.0409 irPasses.exceptionRegionPreparation=0.401 backend=7.33 other=0.486"
          },
          {
            "name": "tbc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query medical cast filter: compilation",
            "value": 50.841,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=37.2 irGeneration=9.07 irPasses.noThrowInference=0.0206 irPasses.exceptionRegionPreparation=0.0901 backend=4.22 other=0.335"
          },
          {
            "name": "tbc query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark scan: compilation",
            "value": 6.18,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.39 irGeneration=1.25 irPasses.noThrowInference=0.00549 irPasses.exceptionRegionPreparation=0.0235 backend=1.37 other=0.132"
          },
          {
            "name": "tbc-jit query nexmark scan: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q1 map: compilation",
            "value": 3.436,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.91 irGeneration=0.482 irPasses.exceptionRegionPreparation=0.0179 backend=0.875 other=0.11"
          },
          {
            "name": "tbc-jit query nexmark q1 map: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: compilation",
            "value": 7.269,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.28 irGeneration=1.42 irPasses.noThrowInference=0.00574 irPasses.exceptionRegionPreparation=0.0245 backend=1.39 other=0.139"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: compilation",
            "value": 53.45,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=29.2 irGeneration=13.5 irPasses.noThrowInference=0.0439 irPasses.exceptionRegionPreparation=0.459 backend=9.81 other=0.632"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: execution",
            "value": 19,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: compilation",
            "value": 146.722,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=80 irGeneration=44.3 irPasses.noThrowInference=0.137 irPasses.exceptionRegionPreparation=0.894 backend=20.4 other=1.53"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: execution",
            "value": 21,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: compilation",
            "value": 129.245,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=69.3 irGeneration=38.8 irPasses.noThrowInference=0.129 irPasses.exceptionRegionPreparation=0.866 backend=18.7 other=1.5"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb filter group sum: compilation",
            "value": 12.693,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.46 irGeneration=1.85 irPasses.noThrowInference=0.00963 irPasses.exceptionRegionPreparation=0.0282 backend=2.19 other=0.171"
          },
          {
            "name": "tbc-jit query ysb filter group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: compilation",
            "value": 13.409,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.68 irGeneration=2.43 irPasses.noThrowInference=0.00948 irPasses.exceptionRegionPreparation=0.0303 backend=2.08 other=0.18"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: compilation",
            "value": 18.241,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.8 irGeneration=3.1 irPasses.noThrowInference=0.0129 irPasses.exceptionRegionPreparation=0.0412 backend=2.98 other=0.205"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: execution",
            "value": 155,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group count: compilation",
            "value": 16.994,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=2.52 irPasses.noThrowInference=0.0123 irPasses.exceptionRegionPreparation=0.0361 backend=2.74 other=0.198"
          },
          {
            "name": "tbc-jit query lrb sliding group count: execution",
            "value": 103,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: compilation",
            "value": 12.986,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.69 irGeneration=1.85 irPasses.noThrowInference=0.00976 irPasses.exceptionRegionPreparation=0.0291 backend=2.24 other=0.171"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: compilation",
            "value": 19.134,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=12 irGeneration=3.19 irPasses.noThrowInference=0.016 irPasses.exceptionRegionPreparation=0.0467 backend=3.58 other=0.198"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs range filter: compilation",
            "value": 7.069,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.92 irGeneration=1.42 irPasses.noThrowInference=0.00537 irPasses.exceptionRegionPreparation=0.0262 backend=1.41 other=0.142"
          },
          {
            "name": "tbc-jit query debs range filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs union: compilation",
            "value": 6.162,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.34 irGeneration=1.05 irPasses.noThrowInference=0.00739 irPasses.exceptionRegionPreparation=0.0377 backend=1.5 other=0.184"
          },
          {
            "name": "tbc-jit query debs union: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: compilation",
            "value": 3.692,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.07 irGeneration=0.6 irPasses.exceptionRegionPreparation=0.0214 backend=0.893 other=0.11"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested maps: compilation",
            "value": 4.438,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.6 irGeneration=0.701 irPasses.exceptionRegionPreparation=0.0179 backend=1.01 other=0.126"
          },
          {
            "name": "tbc-jit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query round all integer widths: compilation",
            "value": 9.44,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.33 irGeneration=1.34 irPasses.noThrowInference=0.00654 irPasses.exceptionRegionPreparation=0.0301 backend=1.55 other=0.14"
          },
          {
            "name": "tbc-jit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query string concat: compilation",
            "value": 6.09,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.56 irGeneration=1.09 irPasses.noThrowInference=0.00531 irPasses.exceptionRegionPreparation=0.0267 backend=1.27 other=0.131"
          },
          {
            "name": "tbc-jit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query filter on string concat: compilation",
            "value": 5.283,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.99 irGeneration=1.04 irPasses.exceptionRegionPreparation=0.0186 backend=1.13 other=0.122"
          },
          {
            "name": "tbc-jit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query varsized in list filter: compilation",
            "value": 4.186,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.32 irGeneration=0.737 irPasses.exceptionRegionPreparation=0.0204 backend=0.985 other=0.107"
          },
          {
            "name": "tbc-jit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested json scan: compilation",
            "value": 3.439,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.7 irGeneration=0.682 irPasses.exceptionRegionPreparation=0.019 backend=0.928 other=0.112"
          },
          {
            "name": "tbc-jit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query widest schema scan: compilation",
            "value": 13449.523,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.09e+04 irGeneration=2.55e+03 irPasses.noThrowInference=0.492 irPasses.exceptionRegionPreparation=1.14 backend=47.4 other=4.47"
          },
          {
            "name": "tbc-jit query widest schema scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: compilation",
            "value": 14.951,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.24 irGeneration=3.34 irPasses.noThrowInference=0.0155 irPasses.exceptionRegionPreparation=0.0838 backend=2.95 other=0.228"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling median of expression: compilation",
            "value": 11.501,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.31 irGeneration=2.58 irPasses.noThrowInference=0.0114 irPasses.exceptionRegionPreparation=0.0715 backend=2.27 other=0.212"
          },
          {
            "name": "tbc-jit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding group count: compilation",
            "value": 8.995,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.19 irGeneration=1.71 irPasses.noThrowInference=0.0083 irPasses.exceptionRegionPreparation=0.0248 backend=1.89 other=0.164"
          },
          {
            "name": "tbc-jit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query aggregation of union: compilation",
            "value": 5.966,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.87 irGeneration=1.25 irPasses.noThrowInference=0.00863 irPasses.exceptionRegionPreparation=0.0391 backend=1.55 other=0.203"
          },
          {
            "name": "tbc-jit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling left outer join: compilation",
            "value": 73.095,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.5 irGeneration=20.2 irPasses.noThrowInference=0.0699 irPasses.exceptionRegionPreparation=0.625 backend=13.1 other=0.799"
          },
          {
            "name": "tbc-jit query tumbling left outer join: execution",
            "value": 57,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling full outer join: compilation",
            "value": 73.478,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.2 irGeneration=20.4 irPasses.noThrowInference=0.0865 irPasses.exceptionRegionPreparation=0.647 backend=13.2 other=0.801"
          },
          {
            "name": "tbc-jit query tumbling full outer join: execution",
            "value": 65,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding right outer join: compilation",
            "value": 72.346,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.3 irGeneration=19.3 irPasses.noThrowInference=0.0629 irPasses.exceptionRegionPreparation=0.63 backend=13.1 other=0.762"
          },
          {
            "name": "tbc-jit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding inner join: compilation",
            "value": 45.226,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=26 irGeneration=9.49 irPasses.noThrowInference=0.04 irPasses.exceptionRegionPreparation=0.434 backend=8.86 other=0.512"
          },
          {
            "name": "tbc-jit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: compilation",
            "value": 42.629,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=24.4 irGeneration=8.79 irPasses.noThrowInference=0.0383 irPasses.exceptionRegionPreparation=0.42 backend=8.43 other=0.476"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query medical cast filter: compilation",
            "value": 51.122,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.7 irGeneration=9.05 irPasses.noThrowInference=0.0225 irPasses.exceptionRegionPreparation=0.0926 backend=4.91 other=0.35"
          },
          {
            "name": "tbc-jit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark scan: compilation",
            "value": 188.602,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.35 irGeneration=1.27 irPasses.noThrowInference=0.00538 irPasses.exceptionRegionPreparation=0.0238 cpp.loweringFromIR=1.21 cpp.compile=183 other=0.153"
          },
          {
            "name": "cpp query nexmark scan: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q1 map: compilation",
            "value": 135.238,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.88 irGeneration=0.46 irPasses.exceptionRegionPreparation=0.018 cpp.loweringFromIR=0.64 cpp.compile=132 other=0.166"
          },
          {
            "name": "cpp query nexmark q1 map: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q2 filter: compilation",
            "value": 194.644,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.08 irGeneration=1.41 irPasses.noThrowInference=0.0058 irPasses.exceptionRegionPreparation=0.0244 cpp.loweringFromIR=1.3 cpp.compile=188 other=0.219"
          },
          {
            "name": "cpp query nexmark q2 filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: compilation",
            "value": 1417.421,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=29 irGeneration=13.3 irPasses.noThrowInference=0.0464 irPasses.exceptionRegionPreparation=0.471 cpp.loweringFromIR=9.36 cpp.compile=1.36e+03 backend=0.0179 other=0.879"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: execution",
            "value": 11,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: compilation",
            "value": 2487.347,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=78.8 irGeneration=44.2 irPasses.noThrowInference=0.15 irPasses.exceptionRegionPreparation=0.888 cpp.loweringFromIR=20.8 cpp.compile=2.34e+03 backend=0.0101 other=1.73"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: compilation",
            "value": 2243.679,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=67.8 irGeneration=38.2 irPasses.noThrowInference=0.145 irPasses.exceptionRegionPreparation=0.91 cpp.loweringFromIR=18.2 cpp.compile=2.12e+03 backend=0.0105 other=1.73"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb filter group sum: compilation",
            "value": 301.998,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.35 irGeneration=1.86 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.0287 cpp.loweringFromIR=1.98 cpp.compile=289 backend=0.00605 other=0.229"
          },
          {
            "name": "cpp query ysb filter group sum: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb varsized filter group count: compilation",
            "value": 310.696,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.62 irGeneration=2.44 irPasses.noThrowInference=0.0103 irPasses.exceptionRegionPreparation=0.0293 cpp.loweringFromIR=1.9 cpp.compile=297 backend=0.00588 other=0.237"
          },
          {
            "name": "cpp query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group avg: compilation",
            "value": 379.118,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=3.17 irPasses.noThrowInference=0.0131 irPasses.exceptionRegionPreparation=0.0413 cpp.loweringFromIR=2.87 cpp.compile=361 backend=0.00624 other=0.25"
          },
          {
            "name": "cpp query lrb sliding group avg: execution",
            "value": 99,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group count: compilation",
            "value": 341.834,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=2.48 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0365 cpp.loweringFromIR=2.55 cpp.compile=325 backend=0.00596 other=0.231"
          },
          {
            "name": "cpp query lrb sliding group count: execution",
            "value": 44,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: compilation",
            "value": 308.57,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.97 irGeneration=1.85 irPasses.noThrowInference=0.00989 irPasses.exceptionRegionPreparation=0.0298 cpp.loweringFromIR=2.04 cpp.compile=296 backend=0.00557 other=0.267"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: compilation",
            "value": 429.826,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=12.1 irGeneration=3.21 irPasses.noThrowInference=0.0157 irPasses.exceptionRegionPreparation=0.048 cpp.loweringFromIR=3.35 cpp.compile=411 backend=0.00596 other=0.263"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs range filter: compilation",
            "value": 191.839,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4.02 irGeneration=1.5 irPasses.noThrowInference=0.00565 irPasses.exceptionRegionPreparation=0.0265 cpp.loweringFromIR=1.26 cpp.compile=185 other=0.218"
          },
          {
            "name": "cpp query debs range filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs union: compilation",
            "value": 346.091,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.59 irGeneration=1.1 irPasses.noThrowInference=0.00784 irPasses.exceptionRegionPreparation=0.0418 cpp.loweringFromIR=1.33 cpp.compile=340 backend=0.00842 other=0.314"
          },
          {
            "name": "cpp query debs union: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query wide arithmetic expression: compilation",
            "value": 139.629,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.12 irGeneration=0.611 irPasses.exceptionRegionPreparation=0.021 cpp.loweringFromIR=0.671 cpp.compile=136 other=0.126"
          },
          {
            "name": "cpp query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested maps: compilation",
            "value": 152.775,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.64 irGeneration=0.691 irPasses.exceptionRegionPreparation=0.0182 cpp.loweringFromIR=0.907 cpp.compile=148 other=0.164"
          },
          {
            "name": "cpp query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query round all integer widths: compilation",
            "value": 226.151,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.37 irGeneration=1.39 irPasses.noThrowInference=0.00649 irPasses.exceptionRegionPreparation=0.0309 cpp.loweringFromIR=1.47 cpp.compile=216 other=0.219"
          },
          {
            "name": "cpp query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query string concat: compilation",
            "value": 186.209,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.58 irGeneration=1.08 irPasses.noThrowInference=0.0053 irPasses.exceptionRegionPreparation=0.0265 cpp.loweringFromIR=1.12 cpp.compile=180 other=0.155"
          },
          {
            "name": "cpp query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query filter on string concat: compilation",
            "value": 152.965,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.96 irGeneration=1.04 irPasses.exceptionRegionPreparation=0.0198 cpp.loweringFromIR=0.983 cpp.compile=148 other=0.142"
          },
          {
            "name": "cpp query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query varsized in list filter: compilation",
            "value": 145.737,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.31 irGeneration=0.753 irPasses.exceptionRegionPreparation=0.0202 cpp.loweringFromIR=0.792 cpp.compile=142 other=0.168"
          },
          {
            "name": "cpp query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested json scan: compilation",
            "value": 150.175,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.76 irGeneration=0.675 irPasses.exceptionRegionPreparation=0.019 cpp.loweringFromIR=0.696 cpp.compile=147 other=0.138"
          },
          {
            "name": "cpp query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query widest schema scan: compilation",
            "value": 18928.799,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.09e+04 irGeneration=2.71e+03 irPasses.noThrowInference=0.527 irPasses.exceptionRegionPreparation=1.18 cpp.loweringFromIR=44.8 cpp.compile=5.24e+03 backend=0.00538 other=5.42"
          },
          {
            "name": "cpp query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "cpp query tumbling all aggregates: compilation",
            "value": 410.674,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.06 irGeneration=3.38 irPasses.noThrowInference=0.0147 irPasses.exceptionRegionPreparation=0.0845 cpp.loweringFromIR=2.86 cpp.compile=396 backend=0.00644 other=0.29"
          },
          {
            "name": "cpp query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling median of expression: compilation",
            "value": 335.309,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.44 irGeneration=2.59 irPasses.noThrowInference=0.012 irPasses.exceptionRegionPreparation=0.0773 cpp.loweringFromIR=2.09 cpp.compile=324 backend=0.00559 other=0.254"
          },
          {
            "name": "cpp query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding group count: compilation",
            "value": 272.384,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.34 irGeneration=1.71 irPasses.noThrowInference=0.00867 irPasses.exceptionRegionPreparation=0.0257 cpp.loweringFromIR=1.67 cpp.compile=263 backend=0.0057 other=0.202"
          },
          {
            "name": "cpp query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query aggregation of union: compilation",
            "value": 441.761,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.1 irGeneration=1.3 irPasses.noThrowInference=0.0092 irPasses.exceptionRegionPreparation=0.0456 cpp.loweringFromIR=1.46 cpp.compile=435 backend=0.0123 other=0.308"
          },
          {
            "name": "cpp query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling left outer join: compilation",
            "value": 1691.953,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37 irGeneration=19.4 irPasses.noThrowInference=0.0664 irPasses.exceptionRegionPreparation=0.646 cpp.loweringFromIR=12.9 cpp.compile=1.62e+03 backend=0.00967 other=1.04"
          },
          {
            "name": "cpp query tumbling left outer join: execution",
            "value": 22,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling full outer join: compilation",
            "value": 1719.239,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.2 irGeneration=18.8 irPasses.noThrowInference=0.063 irPasses.exceptionRegionPreparation=0.616 cpp.loweringFromIR=12.9 cpp.compile=1.65e+03 backend=0.00895 other=0.962"
          },
          {
            "name": "cpp query tumbling full outer join: execution",
            "value": 25,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding right outer join: compilation",
            "value": 1622.85,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.7 irGeneration=19 irPasses.noThrowInference=0.0632 irPasses.exceptionRegionPreparation=0.64 cpp.loweringFromIR=12.9 cpp.compile=1.55e+03 backend=0.00913 other=0.967"
          },
          {
            "name": "cpp query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding inner join: compilation",
            "value": 1156.852,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=25 irGeneration=9.64 irPasses.noThrowInference=0.0419 irPasses.exceptionRegionPreparation=0.448 cpp.loweringFromIR=8.91 cpp.compile=1.11e+03 backend=0.00895 other=0.684"
          },
          {
            "name": "cpp query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested join quoted identifiers: compilation",
            "value": 1060.882,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23.7 irGeneration=8.92 irPasses.noThrowInference=0.0371 irPasses.exceptionRegionPreparation=0.402 cpp.loweringFromIR=8.27 cpp.compile=1.02e+03 backend=0.00835 other=0.649"
          },
          {
            "name": "cpp query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query medical cast filter: compilation",
            "value": 581.057,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.8 irGeneration=9.11 irPasses.noThrowInference=0.0222 irPasses.exceptionRegionPreparation=0.0901 cpp.loweringFromIR=5.06 cpp.compile=529 other=0.401"
          },
          {
            "name": "cpp query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: compilation",
            "value": 75.217,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds\npasses tracing=3.44 irGeneration=1.28 irPasses.noThrowInference=0.00538 irPasses.exceptionRegionPreparation=0.0232 asmjit.compile=3.25 mlir.loweringFromIR=2.98 mlir.pipeline=8.98 jit.codegen=37.2 jit.compile=53.5 other=0.646"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: execution",
            "value": 67,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: compilation",
            "value": 43.61,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.86 irGeneration=0.474 irPasses.exceptionRegionPreparation=0.0179 asmjit.compile=1.7 mlir.loweringFromIR=1.85 mlir.pipeline=5.55 jit.codegen=19.9 jit.compile=30.4 other=0.486"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: execution",
            "value": 39,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: compilation",
            "value": 78.844,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds\npasses tracing=4.02 irGeneration=1.42 irPasses.noThrowInference=0.00576 irPasses.exceptionRegionPreparation=0.0242 asmjit.compile=3.45 mlir.loweringFromIR=3.13 mlir.pipeline=9.42 jit.codegen=38.2 jit.compile=55.4 other=0.633"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: execution",
            "value": 69,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 1191.99,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=39.5 irGeneration=13.4 irPasses.noThrowInference=0.0505 irPasses.exceptionRegionPreparation=0.481 asmjit.compile=39.3 mlir.loweringFromIR=51.1 mlir.pipeline=220 llvm.optimizerBuild=0.0306 jit.codegen=443 jit.compile=827 other=5.79"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: execution",
            "value": 314,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: compilation",
            "value": 1477.008,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds\npasses tracing=87.6 irGeneration=46.6 irPasses.noThrowInference=0.145 irPasses.exceptionRegionPreparation=0.941 asmjit.compile=159 mlir.loweringFromIR=75.7 mlir.pipeline=329 llvm.optimizerBuild=0.0196 jit.codegen=460 jit.compile=764 other=9.78"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: execution",
            "value": 696,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1353.51,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds\npasses tracing=75.5 irGeneration=38.6 irPasses.noThrowInference=0.132 irPasses.exceptionRegionPreparation=0.918 asmjit.compile=130 mlir.loweringFromIR=67.3 mlir.pipeline=296 llvm.optimizerBuild=0.0239 jit.codegen=434 jit.compile=720 other=7.89"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: execution",
            "value": 593,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: compilation",
            "value": 140.685,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=8.16 irGeneration=1.87 irPasses.noThrowInference=0.00963 irPasses.exceptionRegionPreparation=0.0285 asmjit.compile=4.5 mlir.loweringFromIR=5.14 mlir.pipeline=13.4 llvm.optimizerBuild=0.00815 jit.codegen=61.6 jit.compile=104 other=1.19"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: execution",
            "value": 83,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: compilation",
            "value": 137.296,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds\npasses tracing=8.38 irGeneration=2.42 irPasses.noThrowInference=0.00972 irPasses.exceptionRegionPreparation=0.0283 asmjit.compile=4.33 mlir.loweringFromIR=4.52 mlir.pipeline=12.8 llvm.optimizerBuild=0.00699 jit.codegen=59.7 jit.compile=102 other=1.15"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: execution",
            "value": 79,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: compilation",
            "value": 199.766,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=3.06 irPasses.noThrowInference=0.0131 irPasses.exceptionRegionPreparation=0.041 asmjit.compile=6.54 mlir.loweringFromIR=8.55 mlir.pipeline=24.4 llvm.optimizerBuild=0.00824 jit.codegen=73.9 jit.compile=141 other=1.33"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: execution",
            "value": 119,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: compilation",
            "value": 190.685,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds\npasses tracing=11.2 irGeneration=2.57 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0356 asmjit.compile=5.12 mlir.loweringFromIR=7.53 mlir.pipeline=21.4 llvm.optimizerBuild=0.00814 jit.codegen=75 jit.compile=139 other=1.22"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: execution",
            "value": 116,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: compilation",
            "value": 142.47,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds\npasses tracing=8.65 irGeneration=1.83 irPasses.noThrowInference=0.0105 irPasses.exceptionRegionPreparation=0.0281 asmjit.compile=4.76 mlir.loweringFromIR=6.1 mlir.pipeline=13.5 llvm.optimizerBuild=0.00671 jit.codegen=61.8 jit.compile=104 other=1.16"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: execution",
            "value": 84,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: compilation",
            "value": 202.692,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=3.18 irPasses.noThrowInference=0.0153 irPasses.exceptionRegionPreparation=0.0476 asmjit.compile=8.13 mlir.loweringFromIR=8.63 mlir.pipeline=22.3 llvm.optimizerBuild=0.00675 jit.codegen=88.6 jit.compile=145 other=1.46"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: execution",
            "value": 97,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: compilation",
            "value": 77.922,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds\npasses tracing=4.06 irGeneration=1.42 irPasses.noThrowInference=0.00593 irPasses.exceptionRegionPreparation=0.0263 asmjit.compile=3.42 mlir.loweringFromIR=3.11 mlir.pipeline=9.35 jit.codegen=38.2 jit.compile=55 other=0.687"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: execution",
            "value": 69,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: compilation",
            "value": 127.872,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds\npasses tracing=3.63 irGeneration=1.07 irPasses.noThrowInference=0.00823 irPasses.exceptionRegionPreparation=0.0428 asmjit.compile=3.43 mlir.loweringFromIR=5.21 mlir.pipeline=16 llvm.optimizerBuild=0.0102 jit.codegen=58.6 jit.compile=93.5 other=1.36"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: execution",
            "value": 43,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: compilation",
            "value": 48.709,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds\npasses tracing=2.25 irGeneration=0.6 irPasses.exceptionRegionPreparation=0.0215 asmjit.compile=1.74 mlir.loweringFromIR=1.95 mlir.pipeline=5.34 jit.codegen=23.7 jit.compile=35.1 other=0.528"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: execution",
            "value": 43,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: compilation",
            "value": 55.294,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds\npasses tracing=2.64 irGeneration=0.697 irPasses.exceptionRegionPreparation=0.0194 asmjit.compile=2.2 mlir.loweringFromIR=2.22 mlir.pipeline=6.14 jit.codegen=26.9 jit.compile=39.7 other=0.551"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: execution",
            "value": 50,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: compilation",
            "value": 93.99,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds\npasses tracing=6.39 irGeneration=1.35 irPasses.noThrowInference=0.00659 irPasses.exceptionRegionPreparation=0.03 asmjit.compile=4.1 mlir.loweringFromIR=3.88 mlir.pipeline=11 jit.codegen=44.7 jit.compile=65.2 other=0.723"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: execution",
            "value": 81,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: compilation",
            "value": 68.103,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=3.44 irGeneration=1.09 irPasses.noThrowInference=0.00529 irPasses.exceptionRegionPreparation=0.0265 asmjit.compile=3 mlir.loweringFromIR=2.78 mlir.pipeline=8.41 jit.codegen=33.1 jit.compile=47.7 other=0.613"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: execution",
            "value": 61,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: compilation",
            "value": 59.806,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds\npasses tracing=3.06 irGeneration=1.03 irPasses.exceptionRegionPreparation=0.0185 asmjit.compile=2.5 mlir.loweringFromIR=2.48 mlir.pipeline=7 jit.codegen=28.2 jit.compile=41.5 other=0.6"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: execution",
            "value": 52,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: compilation",
            "value": 53.905,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds\npasses tracing=2.3 irGeneration=0.74 irPasses.exceptionRegionPreparation=0.0201 asmjit.compile=2.17 mlir.loweringFromIR=2.13 mlir.pipeline=6.06 jit.codegen=25.9 jit.compile=38.8 other=0.568"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: execution",
            "value": 48,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: compilation",
            "value": 53.055,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds\npasses tracing=1.72 irGeneration=0.652 irPasses.exceptionRegionPreparation=0.0189 asmjit.compile=2.14 mlir.loweringFromIR=1.98 mlir.pipeline=5.71 jit.codegen=27.5 jit.compile=39.1 other=0.631"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: execution",
            "value": 48,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: compilation",
            "value": 17994.938,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds\npasses tracing=1.09e+04 irGeneration=2.69e+03 irPasses.noThrowInference=0.511 irPasses.exceptionRegionPreparation=1.3 asmjit.compile=578 mlir.loweringFromIR=119 mlir.pipeline=467 llvm.optimizerBuild=0.0101 jit.codegen=2.51e+03 jit.compile=3.19e+03 other=22.5"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: execution",
            "value": 3623,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: compilation",
            "value": 211.011,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds\npasses tracing=8.07 irGeneration=3.3 irPasses.noThrowInference=0.0145 irPasses.exceptionRegionPreparation=0.0831 asmjit.compile=7.41 mlir.loweringFromIR=7.42 mlir.pipeline=20.4 llvm.optimizerBuild=0.00699 jit.codegen=101 jit.compile=161 other=1.25"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: execution",
            "value": 91,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: compilation",
            "value": 185.682,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds\npasses tracing=6.22 irGeneration=2.61 irPasses.noThrowInference=0.012 irPasses.exceptionRegionPreparation=0.0757 asmjit.compile=5.78 mlir.loweringFromIR=5.53 mlir.pipeline=16.6 llvm.optimizerBuild=0.00618 jit.codegen=95.5 jit.compile=146 other=1.21"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: execution",
            "value": 85,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: compilation",
            "value": 118.71,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds\npasses tracing=4.99 irGeneration=1.68 irPasses.noThrowInference=0.00835 irPasses.exceptionRegionPreparation=0.0246 asmjit.compile=3.57 mlir.loweringFromIR=3.84 mlir.pipeline=10.5 llvm.optimizerBuild=0.00623 jit.codegen=54.5 jit.compile=91.2 other=1.05"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: execution",
            "value": 68,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: compilation",
            "value": 182.284,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds\npasses tracing=3.6 irGeneration=1.3 irPasses.noThrowInference=0.0103 irPasses.exceptionRegionPreparation=0.0517 asmjit.compile=3.93 mlir.loweringFromIR=5.24 mlir.pipeline=17.9 llvm.optimizerBuild=0.0154 jit.codegen=86.2 jit.compile=144 other=1.64"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: execution",
            "value": 46,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: compilation",
            "value": 1112.445,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=41.9 irGeneration=19.5 irPasses.noThrowInference=0.0691 irPasses.exceptionRegionPreparation=0.664 asmjit.compile=65.8 mlir.loweringFromIR=48.2 mlir.pipeline=226 llvm.optimizerBuild=0.0201 jit.codegen=421 jit.compile=694 other=5.33"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: execution",
            "value": 560,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: compilation",
            "value": 1123.852,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=41.9 irGeneration=20.1 irPasses.noThrowInference=0.0861 irPasses.exceptionRegionPreparation=0.681 asmjit.compile=66.7 mlir.loweringFromIR=47.7 mlir.pipeline=227 llvm.optimizerBuild=0.0193 jit.codegen=425 jit.compile=709 other=5.64"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: execution",
            "value": 508,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: compilation",
            "value": 1081.384,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=41.5 irGeneration=19 irPasses.noThrowInference=0.0676 irPasses.exceptionRegionPreparation=0.658 asmjit.compile=66.2 mlir.loweringFromIR=47.9 mlir.pipeline=221 llvm.optimizerBuild=0.0175 jit.codegen=409 jit.compile=677 other=5.23"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: execution",
            "value": 510,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: compilation",
            "value": 716.047,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds\npasses tracing=28.6 irGeneration=9.02 irPasses.noThrowInference=0.0492 irPasses.exceptionRegionPreparation=0.468 asmjit.compile=29.7 mlir.loweringFromIR=34.3 mlir.pipeline=134 llvm.optimizerBuild=0.0209 jit.codegen=242 jit.compile=473 other=3.62"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: execution",
            "value": 249,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: compilation",
            "value": 720.199,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds\npasses tracing=27.2 irGeneration=8.84 irPasses.noThrowInference=0.0419 irPasses.exceptionRegionPreparation=0.427 asmjit.compile=29.6 mlir.loweringFromIR=33.1 mlir.pipeline=119 llvm.optimizerBuild=0.019 jit.codegen=259 jit.compile=492 other=3.57"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: execution",
            "value": 218,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: compilation",
            "value": 235.946,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=36.8 irGeneration=9.05 irPasses.noThrowInference=0.0208 irPasses.exceptionRegionPreparation=0.0895 asmjit.compile=20.6 mlir.loweringFromIR=10.7 mlir.pipeline=37.2 llvm.optimizerBuild=0.00523 jit.codegen=79 jit.compile=118 other=1.51"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: execution",
            "value": 168,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir suite compilation: total",
            "value": 133552.795,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation: median per pipeline",
            "value": 50.585,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: backend.totalMs",
            "value": 110885.725,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: frontend.totalMs",
            "value": 21826.364,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irGeneration.ms",
            "value": 3783.468,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 57.408,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.noThrowInference.ms",
            "value": 11.592,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.totalMs",
            "value": 71.348,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.codegen.ms",
            "value": 65070.757,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.compile.ms",
            "value": 90937.693,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: llvm.optimizerBuild.ms",
            "value": 3.222,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.loweringFromIR.ms",
            "value": 3651.031,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.pipeline.ms",
            "value": 15752.065,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: tracing.ms",
            "value": 17936.812,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite generated code: ir.operations",
            "value": 2603935,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite execution: geometric mean per query",
            "value": 1.519,
            "unit": "ms",
            "extra": "297 queries"
          },
          {
            "name": "mlir suite execution: benchmark_small/ geometric mean",
            "value": 3.046,
            "unit": "ms",
            "extra": "28 queries"
          },
          {
            "name": "mlir suite execution: bug/ geometric mean",
            "value": 2,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "mlir suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "9 queries"
          },
          {
            "name": "mlir suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "24 queries"
          },
          {
            "name": "mlir suite execution: function/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "65 queries"
          },
          {
            "name": "mlir suite execution: guide/ geometric mean",
            "value": 1.374,
            "unit": "ms",
            "extra": "10 queries"
          },
          {
            "name": "mlir suite execution: inference/ geometric mean",
            "value": 3.35,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "mlir suite execution: operator/ geometric mean",
            "value": 1.234,
            "unit": "ms",
            "extra": "96 queries"
          },
          {
            "name": "mlir suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "mlir suite execution: regression/ geometric mean",
            "value": 1.615,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "mlir suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "mlir suite execution: sources/ geometric mean",
            "value": 14.151,
            "unit": "ms",
            "extra": "23 queries"
          },
          {
            "name": "asmjit suite compilation: total",
            "value": 30788.537,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation: median per pipeline",
            "value": 4.366,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: asmjit.compile.ms",
            "value": 8925.745,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: backend.totalMs",
            "value": 8927.665,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: frontend.totalMs",
            "value": 21745.437,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irGeneration.ms",
            "value": 3818.557,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 55.66,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.noThrowInference.ms",
            "value": 11.714,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.totalMs",
            "value": 69.766,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: tracing.ms",
            "value": 17821.616,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite generated code: ir.operations",
            "value": 2603935,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite execution: geometric mean per query",
            "value": 2.034,
            "unit": "ms",
            "extra": "192 queries"
          },
          {
            "name": "asmjit suite execution: benchmark_small/ geometric mean",
            "value": 2.965,
            "unit": "ms",
            "extra": "28 queries"
          },
          {
            "name": "asmjit suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "asmjit suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "asmjit suite execution: formatter/ geometric mean",
            "value": 1.366,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "asmjit suite execution: function/ geometric mean",
            "value": 1.215,
            "unit": "ms",
            "extra": "43 queries"
          },
          {
            "name": "asmjit suite execution: guide/ geometric mean",
            "value": 1.104,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "asmjit suite execution: inference/ geometric mean",
            "value": 4.229,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "asmjit suite execution: operator/ geometric mean",
            "value": 1.48,
            "unit": "ms",
            "extra": "56 queries"
          },
          {
            "name": "asmjit suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "asmjit suite execution: regression/ geometric mean",
            "value": 3.324,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "asmjit suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "asmjit suite execution: sources/ geometric mean",
            "value": 89.285,
            "unit": "ms",
            "extra": "13 queries"
          },
          {
            "name": "asmjit suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "tbc suite compilation: total",
            "value": 23328.531,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation: median per pipeline",
            "value": 3.668,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: backend.totalMs",
            "value": 1595.876,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: frontend.totalMs",
            "value": 21639.751,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irGeneration.ms",
            "value": 3767.63,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 50.165,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.noThrowInference.ms",
            "value": 10.225,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.totalMs",
            "value": 62.326,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: tracing.ms",
            "value": 17779.643,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite generated code: ir.operations",
            "value": 2603935,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite execution: geometric mean per query",
            "value": 2.183,
            "unit": "ms",
            "extra": "193 queries"
          },
          {
            "name": "tbc suite execution: benchmark_small/ geometric mean",
            "value": 6.412,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "tbc suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "17 queries"
          },
          {
            "name": "tbc suite execution: function/ geometric mean",
            "value": 1.088,
            "unit": "ms",
            "extra": "35 queries"
          },
          {
            "name": "tbc suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "tbc suite execution: inference/ geometric mean",
            "value": 3.534,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "tbc suite execution: operator/ geometric mean",
            "value": 1.574,
            "unit": "ms",
            "extra": "59 queries"
          },
          {
            "name": "tbc suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "tbc suite execution: regression/ geometric mean",
            "value": 2.012,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "tbc suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "tbc suite execution: sources/ geometric mean",
            "value": 90.176,
            "unit": "ms",
            "extra": "13 queries"
          },
          {
            "name": "tbc suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "cpp suite compilation: total",
            "value": 255921.981,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation: median per pipeline",
            "value": 148.95,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: backend.totalMs",
            "value": 234400.89,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.compile.ms",
            "value": 232949.37,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.loweringFromIR.ms",
            "value": 1448.926,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: frontend.totalMs",
            "value": 21391.193,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irGeneration.ms",
            "value": 3629.014,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 52.853,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.noThrowInference.ms",
            "value": 10.821,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.totalMs",
            "value": 65.939,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: tracing.ms",
            "value": 17663.1,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite generated code: ir.operations",
            "value": 2603935,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite execution: geometric mean per query",
            "value": 1.634,
            "unit": "ms",
            "extra": "258 queries"
          },
          {
            "name": "cpp suite execution: benchmark_small/ geometric mean",
            "value": 3.644,
            "unit": "ms",
            "extra": "28 queries"
          },
          {
            "name": "cpp suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "cpp suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "cpp suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "cpp suite execution: function/ geometric mean",
            "value": 1.011,
            "unit": "ms",
            "extra": "63 queries"
          },
          {
            "name": "cpp suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "cpp suite execution: inference/ geometric mean",
            "value": 4.12,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "16 queries"
          },
          {
            "name": "cpp suite execution: operator/ geometric mean",
            "value": 1.299,
            "unit": "ms",
            "extra": "84 queries"
          },
          {
            "name": "cpp suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "cpp suite execution: regression/ geometric mean",
            "value": 1.879,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "cpp suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "cpp suite execution: sources/ geometric mean",
            "value": 38.481,
            "unit": "ms",
            "extra": "16 queries"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "name": "Philipp Grulich",
            "username": "PhilippGrulich",
            "email": "philippgrulich@hotmail.de"
          },
          "committer": {
            "name": "GitHub",
            "username": "web-flow",
            "email": "noreply@github.com"
          },
          "id": "fbab708e92efc884974f2231e80dea41dc38084b",
          "message": "Fix the NebulaStream job: fmt include, ambiguous memcmp, untimed benchmark queries (#563)",
          "timestamp": "2026-12-11T16:29:00Z",
          "url": "https://github.com/nebulastream/nautilus/commit/fbab708e92efc884974f2231e80dea41dc38084b"
        },
        "date": 1797306662584,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "mlir query nexmark scan: compilation",
            "value": 83.055,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.72 irGeneration=1.39 irPasses.noThrowInference=0.00595 irPasses.exceptionRegionPreparation=0.0305 mlir.loweringFromIR=3.03 mlir.pipeline=10.2 jit.codegen=42.7 jit.compile=62.8 other=0.808"
          },
          {
            "name": "mlir query nexmark scan: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q1 map: compilation",
            "value": 47.527,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=2.01 irGeneration=0.556 irPasses.exceptionRegionPreparation=0.0225 mlir.loweringFromIR=1.88 mlir.pipeline=6.18 jit.codegen=22.7 jit.compile=35.2 other=0.607"
          },
          {
            "name": "mlir query nexmark q1 map: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q2 filter: compilation",
            "value": 86.368,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.52 irGeneration=1.58 irPasses.noThrowInference=0.0066 irPasses.exceptionRegionPreparation=0.032 mlir.loweringFromIR=3.19 mlir.pipeline=10.9 jit.codegen=43.8 jit.compile=64.7 other=0.802"
          },
          {
            "name": "mlir query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 771.241,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=30.8 irGeneration=14.6 irPasses.noThrowInference=0.0785 irPasses.exceptionRegionPreparation=0.581 mlir.loweringFromIR=27.4 mlir.pipeline=123 llvm.optimizerBuild=0.0291 jit.codegen=324 jit.compile=558 other=7.23"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: execution",
            "value": 11,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: compilation",
            "value": 1376.387,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=90.1 irGeneration=49.3 irPasses.noThrowInference=0.209 irPasses.exceptionRegionPreparation=1.31 mlir.loweringFromIR=59.9 mlir.pipeline=281 llvm.optimizerBuild=0.0204 jit.codegen=524 jit.compile=881 other=12.4"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1269.177,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=78.2 irGeneration=44.6 irPasses.noThrowInference=0.199 irPasses.exceptionRegionPreparation=1.43 mlir.loweringFromIR=56.3 mlir.pipeline=262 llvm.optimizerBuild=0.0221 jit.codegen=484 jit.compile=817 other=11.6"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb filter group sum: compilation",
            "value": 150.589,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=9.12 irGeneration=2.06 irPasses.noThrowInference=0.0124 irPasses.exceptionRegionPreparation=0.0361 mlir.loweringFromIR=4.28 mlir.pipeline=14.7 llvm.optimizerBuild=0.00883 jit.codegen=68.2 jit.compile=117 other=1.45"
          },
          {
            "name": "mlir query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb varsized filter group count: compilation",
            "value": 150.965,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=9.3 irGeneration=2.76 irPasses.noThrowInference=0.0134 irPasses.exceptionRegionPreparation=0.0368 mlir.loweringFromIR=4.16 mlir.pipeline=14.7 llvm.optimizerBuild=0.00865 jit.codegen=67.7 jit.compile=117 other=1.41"
          },
          {
            "name": "mlir query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group avg: compilation",
            "value": 193.533,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=12.8 irGeneration=3.41 irPasses.noThrowInference=0.021 irPasses.exceptionRegionPreparation=0.0488 mlir.loweringFromIR=6.13 mlir.pipeline=20.7 llvm.optimizerBuild=0.00931 jit.codegen=82.5 jit.compile=147 other=1.67"
          },
          {
            "name": "mlir query lrb sliding group avg: execution",
            "value": 58,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group count: compilation",
            "value": 193.64,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=12.7 irGeneration=2.85 irPasses.noThrowInference=0.0165 irPasses.exceptionRegionPreparation=0.0427 mlir.loweringFromIR=5.29 mlir.pipeline=17.5 llvm.optimizerBuild=0.00841 jit.codegen=84.8 jit.compile=152 other=1.56"
          },
          {
            "name": "mlir query lrb sliding group count: execution",
            "value": 35,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: compilation",
            "value": 156.528,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=9.46 irGeneration=2.05 irPasses.noThrowInference=0.0127 irPasses.exceptionRegionPreparation=0.0367 mlir.loweringFromIR=4.44 mlir.pipeline=15.1 llvm.optimizerBuild=0.00828 jit.codegen=70.5 jit.compile=120 other=1.44"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: compilation",
            "value": 217.458,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=13.2 irGeneration=3.51 irPasses.noThrowInference=0.0222 irPasses.exceptionRegionPreparation=0.0558 mlir.loweringFromIR=7.25 mlir.pipeline=24.2 llvm.optimizerBuild=0.00864 jit.codegen=101 jit.compile=165 other=1.82"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs range filter: compilation",
            "value": 86.803,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4.8 irGeneration=1.62 irPasses.noThrowInference=0.00654 irPasses.exceptionRegionPreparation=0.033 mlir.loweringFromIR=3.11 mlir.pipeline=10.5 jit.codegen=44.1 jit.compile=64.8 other=0.782"
          },
          {
            "name": "mlir query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs union: compilation",
            "value": 108.906,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.39 irGeneration=1.07 irPasses.noThrowInference=0.0108 irPasses.exceptionRegionPreparation=0.0564 mlir.loweringFromIR=3.6 mlir.pipeline=13.2 llvm.optimizerBuild=0.0121 jit.codegen=51.9 jit.compile=83.5 other=1.67"
          },
          {
            "name": "mlir query debs union: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query wide arithmetic expression: compilation",
            "value": 53.177,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.17 irGeneration=0.711 irPasses.exceptionRegionPreparation=0.0252 mlir.loweringFromIR=1.94 mlir.pipeline=6.02 jit.codegen=27.1 jit.compile=40.8 other=0.594"
          },
          {
            "name": "mlir query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested maps: compilation",
            "value": 60.415,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=3.17 irGeneration=0.794 irPasses.exceptionRegionPreparation=0.0242 mlir.loweringFromIR=2.19 mlir.pipeline=6.9 jit.codegen=30.5 jit.compile=45.9 other=0.647"
          },
          {
            "name": "mlir query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query round all integer widths: compilation",
            "value": 100.055,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.72 irGeneration=1.55 irPasses.noThrowInference=0.00757 irPasses.exceptionRegionPreparation=0.0372 mlir.loweringFromIR=3.82 mlir.pipeline=12.3 jit.codegen=49.1 jit.compile=73.7 other=0.855"
          },
          {
            "name": "mlir query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query string concat: compilation",
            "value": 74.855,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.72 irGeneration=1.27 irPasses.noThrowInference=0.00633 irPasses.exceptionRegionPreparation=0.0354 mlir.loweringFromIR=2.81 mlir.pipeline=9.73 jit.codegen=37.9 jit.compile=55.6 other=0.746"
          },
          {
            "name": "mlir query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query filter on string concat: compilation",
            "value": 64.819,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.23 irGeneration=1.21 irPasses.noThrowInference=0.00617 irPasses.exceptionRegionPreparation=0.0254 mlir.loweringFromIR=2.49 mlir.pipeline=7.93 jit.codegen=32 jit.compile=48.3 other=0.706"
          },
          {
            "name": "mlir query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query varsized in list filter: compilation",
            "value": 59.484,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.49 irGeneration=0.891 irPasses.noThrowInference=0.00518 irPasses.exceptionRegionPreparation=0.0256 mlir.loweringFromIR=2.2 mlir.pipeline=6.84 jit.codegen=29.9 jit.compile=45.5 other=0.649"
          },
          {
            "name": "mlir query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested json scan: compilation",
            "value": 58.454,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.89 irGeneration=0.767 irPasses.exceptionRegionPreparation=0.0255 mlir.loweringFromIR=2.04 mlir.pipeline=6.5 jit.codegen=31.3 jit.compile=45.7 other=0.625"
          },
          {
            "name": "mlir query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query widest schema scan: compilation",
            "value": 29830.258,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.74e+04 irGeneration=8.44e+03 irPasses.noThrowInference=0.559 irPasses.exceptionRegionPreparation=1.41 mlir.loweringFromIR=111 mlir.pipeline=446 llvm.optimizerBuild=0.00916 jit.codegen=2.71e+03 jit.compile=3.45e+03 other=20.6"
          },
          {
            "name": "mlir query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "mlir query tumbling all aggregates: compilation",
            "value": 219.255,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.84 irGeneration=3.6 irPasses.noThrowInference=0.0182 irPasses.exceptionRegionPreparation=0.103 mlir.loweringFromIR=6.48 mlir.pipeline=22.3 llvm.optimizerBuild=0.00903 jit.codegen=107 jit.compile=174 other=1.72"
          },
          {
            "name": "mlir query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling median of expression: compilation",
            "value": 198.962,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.79 irGeneration=2.84 irPasses.noThrowInference=0.0151 irPasses.exceptionRegionPreparation=0.0954 mlir.loweringFromIR=5.29 mlir.pipeline=18.3 llvm.optimizerBuild=0.00839 jit.codegen=102 jit.compile=162 other=1.53"
          },
          {
            "name": "mlir query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding group count: compilation",
            "value": 131.264,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.62 irGeneration=1.87 irPasses.noThrowInference=0.0105 irPasses.exceptionRegionPreparation=0.0318 mlir.loweringFromIR=3.64 mlir.pipeline=11.8 llvm.optimizerBuild=0.00828 jit.codegen=61.5 jit.compile=105 other=1.31"
          },
          {
            "name": "mlir query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query aggregation of union: compilation",
            "value": 145.308,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.09 irGeneration=1.32 irPasses.noThrowInference=0.0137 irPasses.exceptionRegionPreparation=0.063 mlir.loweringFromIR=3.79 mlir.pipeline=13.6 llvm.optimizerBuild=0.0164 jit.codegen=69.7 jit.compile=118 other=2.09"
          },
          {
            "name": "mlir query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling left outer join: compilation",
            "value": 1050.054,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=42 irGeneration=22.8 irPasses.noThrowInference=0.124 irPasses.exceptionRegionPreparation=0.89 mlir.loweringFromIR=38.6 mlir.pipeline=174 llvm.optimizerBuild=0.0196 jit.codegen=457 jit.compile=756 other=7.99"
          },
          {
            "name": "mlir query tumbling left outer join: execution",
            "value": 18,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling full outer join: compilation",
            "value": 1036.022,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.6 irGeneration=22.1 irPasses.noThrowInference=0.117 irPasses.exceptionRegionPreparation=0.878 mlir.loweringFromIR=38.1 mlir.pipeline=171 llvm.optimizerBuild=0.0184 jit.codegen=453 jit.compile=751 other=7.59"
          },
          {
            "name": "mlir query tumbling full outer join: execution",
            "value": 19,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding right outer join: compilation",
            "value": 1037.195,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.3 irGeneration=22.8 irPasses.noThrowInference=0.12 irPasses.exceptionRegionPreparation=0.846 mlir.loweringFromIR=38.6 mlir.pipeline=172 llvm.optimizerBuild=0.0198 jit.codegen=450 jit.compile=746 other=7.99"
          },
          {
            "name": "mlir query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding inner join: compilation",
            "value": 631.037,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=27.4 irGeneration=10.5 irPasses.noThrowInference=0.0654 irPasses.exceptionRegionPreparation=0.537 mlir.loweringFromIR=24.6 mlir.pipeline=106 llvm.optimizerBuild=0.0157 jit.codegen=256 jit.compile=454 other=5.25"
          },
          {
            "name": "mlir query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested join quoted identifiers: compilation",
            "value": 605.247,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=25.9 irGeneration=9.96 irPasses.noThrowInference=0.063 irPasses.exceptionRegionPreparation=0.52 mlir.loweringFromIR=23.1 mlir.pipeline=96.8 llvm.optimizerBuild=0.016 jit.codegen=247 jit.compile=441 other=4.91"
          },
          {
            "name": "mlir query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query medical cast filter: compilation",
            "value": 248.834,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=41.7 irGeneration=10.7 irPasses.noThrowInference=0.0389 irPasses.exceptionRegionPreparation=0.102 mlir.loweringFromIR=10.3 mlir.pipeline=42.8 llvm.optimizerBuild=0.00684 jit.codegen=92.5 jit.compile=140 other=2.12"
          },
          {
            "name": "mlir query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark scan: compilation",
            "value": 8.877,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.67 irGeneration=1.42 irPasses.noThrowInference=0.0063 irPasses.exceptionRegionPreparation=0.0304 asmjit.compile=3.53 backend=0.0553 other=0.154"
          },
          {
            "name": "asmjit query nexmark scan: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q1 map: compilation",
            "value": 4.573,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=2.02 irGeneration=0.528 irPasses.exceptionRegionPreparation=0.023 asmjit.compile=1.8 backend=0.0555 other=0.126"
          },
          {
            "name": "asmjit query nexmark q1 map: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q2 filter: compilation",
            "value": 10.417,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.83 irGeneration=1.59 irPasses.noThrowInference=0.00676 irPasses.exceptionRegionPreparation=0.0317 asmjit.compile=3.78 backend=0.0541 other=0.175"
          },
          {
            "name": "asmjit query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: compilation",
            "value": 79.608,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=30 irGeneration=14.2 irPasses.noThrowInference=0.0707 irPasses.exceptionRegionPreparation=0.568 asmjit.compile=33.5 backend=0.0731 other=0.964"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: execution",
            "value": 9,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: compilation",
            "value": 288.002,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=90.1 irGeneration=50.8 irPasses.noThrowInference=0.204 irPasses.exceptionRegionPreparation=1.41 asmjit.compile=143 backend=0.0803 other=2.31"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: compilation",
            "value": 245.47,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=78 irGeneration=44.4 irPasses.noThrowInference=0.183 irPasses.exceptionRegionPreparation=1.36 asmjit.compile=119 backend=0.0803 other=2.04"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb filter group sum: compilation",
            "value": 16.205,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.89 irGeneration=2.26 irPasses.noThrowInference=0.0123 irPasses.exceptionRegionPreparation=0.0353 asmjit.compile=4.81 backend=0.0515 other=0.223"
          },
          {
            "name": "asmjit query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb varsized filter group count: compilation",
            "value": 17.183,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=9.18 irGeneration=2.95 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.0364 asmjit.compile=4.76 backend=0.053 other=0.254"
          },
          {
            "name": "asmjit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group avg: compilation",
            "value": 23.855,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=12.5 irGeneration=3.74 irPasses.noThrowInference=0.019 irPasses.exceptionRegionPreparation=0.0518 asmjit.compile=7.37 backend=0.0558 other=0.261"
          },
          {
            "name": "asmjit query lrb sliding group avg: execution",
            "value": 64,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group count: compilation",
            "value": 21.43,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=12.4 irGeneration=2.98 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.0423 asmjit.compile=5.75 backend=0.052 other=0.239"
          },
          {
            "name": "asmjit query lrb sliding group count: execution",
            "value": 41,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: compilation",
            "value": 17.044,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=9.24 irGeneration=2.31 irPasses.noThrowInference=0.013 irPasses.exceptionRegionPreparation=0.0359 asmjit.compile=5.29 backend=0.0523 other=0.237"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: compilation",
            "value": 25.785,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=12.6 irGeneration=3.69 irPasses.noThrowInference=0.0223 irPasses.exceptionRegionPreparation=0.0559 asmjit.compile=9.11 backend=0.0575 other=0.258"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs range filter: compilation",
            "value": 9.986,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4.35 irGeneration=1.6 irPasses.noThrowInference=0.00657 irPasses.exceptionRegionPreparation=0.0327 asmjit.compile=3.75 backend=0.053 other=0.164"
          },
          {
            "name": "asmjit query debs range filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs union: compilation",
            "value": 8.171,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.3 irGeneration=1.11 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.055 asmjit.compile=3.36 backend=0.0635 other=0.242"
          },
          {
            "name": "asmjit query debs union: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query wide arithmetic expression: compilation",
            "value": 5.227,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.45 irGeneration=0.715 irPasses.exceptionRegionPreparation=0.0267 asmjit.compile=1.86 backend=0.047 other=0.125"
          },
          {
            "name": "asmjit query nested maps: compilation",
            "value": 6.269,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.9 irGeneration=0.797 irPasses.exceptionRegionPreparation=0.0237 asmjit.compile=2.35 backend=0.0485 other=0.139"
          },
          {
            "name": "asmjit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query round all integer widths: compilation",
            "value": 13.018,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.78 irGeneration=1.54 irPasses.noThrowInference=0.00762 irPasses.exceptionRegionPreparation=0.0375 asmjit.compile=4.46 backend=0.0562 other=0.173"
          },
          {
            "name": "asmjit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query string concat: compilation",
            "value": 8.347,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.77 irGeneration=1.26 irPasses.noThrowInference=0.00634 irPasses.exceptionRegionPreparation=0.0349 asmjit.compile=3.15 backend=0.0484 other=0.165"
          },
          {
            "name": "asmjit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query filter on string concat: compilation",
            "value": 7.293,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.16 irGeneration=1.22 irPasses.noThrowInference=0.0059 irPasses.exceptionRegionPreparation=0.0251 asmjit.compile=2.7 backend=0.0486 other=0.146"
          },
          {
            "name": "asmjit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query varsized in list filter: compilation",
            "value": 6.041,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.56 irGeneration=0.883 irPasses.noThrowInference=0.00509 irPasses.exceptionRegionPreparation=0.0253 asmjit.compile=2.31 backend=0.0509 other=0.135"
          },
          {
            "name": "asmjit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested json scan: compilation",
            "value": 5.364,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.95 irGeneration=0.8 irPasses.exceptionRegionPreparation=0.0256 asmjit.compile=2.3 backend=0.0487 other=0.141"
          },
          {
            "name": "asmjit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query widest schema scan: compilation",
            "value": 26866.82,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.75e+04 irGeneration=8.84e+03 irPasses.noThrowInference=0.561 irPasses.exceptionRegionPreparation=1.33 asmjit.compile=525 backend=0.0797 other=4.34"
          },
          {
            "name": "asmjit query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "asmjit query tumbling all aggregates: compilation",
            "value": 20.786,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.58 irGeneration=3.71 irPasses.noThrowInference=0.0188 irPasses.exceptionRegionPreparation=0.103 asmjit.compile=8 backend=0.0561 other=0.299"
          },
          {
            "name": "asmjit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling median of expression: compilation",
            "value": 16.34,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.64 irGeneration=2.98 irPasses.noThrowInference=0.0145 irPasses.exceptionRegionPreparation=0.0956 asmjit.compile=6.26 backend=0.0551 other=0.269"
          },
          {
            "name": "asmjit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding group count: compilation",
            "value": 11.58,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.2 irGeneration=2.1 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.0318 asmjit.compile=3.91 backend=0.0505 other=0.212"
          },
          {
            "name": "asmjit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query aggregation of union: compilation",
            "value": 8.139,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.93 irGeneration=1.32 irPasses.noThrowInference=0.012 irPasses.exceptionRegionPreparation=0.0542 asmjit.compile=3.55 backend=0.0639 other=0.259"
          },
          {
            "name": "asmjit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling left outer join: compilation",
            "value": 131.915,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.1 irGeneration=22 irPasses.noThrowInference=0.121 irPasses.exceptionRegionPreparation=0.837 asmjit.compile=66.3 backend=0.0788 other=1.37"
          },
          {
            "name": "asmjit query tumbling left outer join: execution",
            "value": 21,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling full outer join: compilation",
            "value": 130.873,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=40.9 irGeneration=22 irPasses.noThrowInference=0.11 irPasses.exceptionRegionPreparation=0.84 asmjit.compile=65.5 backend=0.074 other=1.31"
          },
          {
            "name": "asmjit query tumbling full outer join: execution",
            "value": 23,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding right outer join: compilation",
            "value": 132.593,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.5 irGeneration=22 irPasses.noThrowInference=0.118 irPasses.exceptionRegionPreparation=0.874 asmjit.compile=66.3 backend=0.0772 other=1.36"
          },
          {
            "name": "asmjit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding inner join: compilation",
            "value": 67.213,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=26.7 irGeneration=9.93 irPasses.noThrowInference=0.0641 irPasses.exceptionRegionPreparation=0.544 asmjit.compile=29 backend=0.0752 other=0.801"
          },
          {
            "name": "asmjit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested join quoted identifiers: compilation",
            "value": 64.824,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=25.3 irGeneration=9.79 irPasses.noThrowInference=0.0616 irPasses.exceptionRegionPreparation=0.518 asmjit.compile=28.6 backend=0.0684 other=0.749"
          },
          {
            "name": "asmjit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query medical cast filter: compilation",
            "value": 73.856,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=41.7 irGeneration=10.6 irPasses.noThrowInference=0.0374 irPasses.exceptionRegionPreparation=0.0991 asmjit.compile=20.8 backend=0.0649 other=0.488"
          },
          {
            "name": "asmjit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark scan: compilation",
            "value": 6.491,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.69 irGeneration=1.41 irPasses.noThrowInference=0.00617 irPasses.exceptionRegionPreparation=0.0303 backend=1.12 other=0.154"
          },
          {
            "name": "bc query nexmark scan: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q1 map: compilation",
            "value": 3.407,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=2.09 irGeneration=0.527 irPasses.exceptionRegionPreparation=0.0224 backend=0.601 other=0.13"
          },
          {
            "name": "bc query nexmark q1 map: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: compilation",
            "value": 58.491,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=31.7 irGeneration=15.6 irPasses.noThrowInference=0.0761 irPasses.exceptionRegionPreparation=0.572 backend=9.58 other=0.921"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: execution",
            "value": 36,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join: compilation",
            "value": 167.649,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=90.5 irGeneration=52 irPasses.noThrowInference=0.213 irPasses.exceptionRegionPreparation=1.43 backend=21.4 other=2.13"
          },
          {
            "name": "bc query nexmark q8 tumbling join: execution",
            "value": 34,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: compilation",
            "value": 147.601,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=80.1 irGeneration=44.3 irPasses.noThrowInference=0.181 irPasses.exceptionRegionPreparation=1.34 backend=19.9 other=1.82"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query lrb sliding group count: compilation",
            "value": 18.92,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=13.2 irGeneration=3.04 irPasses.noThrowInference=0.0166 irPasses.exceptionRegionPreparation=0.0433 backend=2.52 other=0.237"
          },
          {
            "name": "bc query lrb sliding group count: execution",
            "value": 217,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: compilation",
            "value": 20.584,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=13.1 irGeneration=3.79 irPasses.noThrowInference=0.0221 irPasses.exceptionRegionPreparation=0.0553 backend=3.28 other=0.257"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query debs union: compilation",
            "value": 6.699,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.83 irGeneration=1.28 irPasses.noThrowInference=0.01 irPasses.exceptionRegionPreparation=0.0551 backend=1.32 other=0.223"
          },
          {
            "name": "bc query debs union: execution",
            "value": 17,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query wide arithmetic expression: compilation",
            "value": 3.742,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.19 irGeneration=0.737 irPasses.exceptionRegionPreparation=0.0301 backend=0.639 other=0.142"
          },
          {
            "name": "bc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested maps: compilation",
            "value": 4.937,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=3.2 irGeneration=0.815 irPasses.exceptionRegionPreparation=0.0242 backend=0.774 other=0.144"
          },
          {
            "name": "bc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query round all integer widths: compilation",
            "value": 10.264,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.95 irGeneration=1.55 irPasses.noThrowInference=0.00723 irPasses.exceptionRegionPreparation=0.0381 backend=1.35 other=0.175"
          },
          {
            "name": "bc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query string concat: compilation",
            "value": 6.48,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=4 irGeneration=1.27 irPasses.noThrowInference=0.00612 irPasses.exceptionRegionPreparation=0.0348 backend=1.02 other=0.156"
          },
          {
            "name": "bc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested json scan: compilation",
            "value": 3.725,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.97 irGeneration=0.759 irPasses.exceptionRegionPreparation=0.0255 backend=0.699 other=0.144"
          },
          {
            "name": "bc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding group count: compilation",
            "value": 9.558,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.59 irGeneration=2.08 irPasses.noThrowInference=0.0112 irPasses.exceptionRegionPreparation=0.0321 backend=1.63 other=0.221"
          },
          {
            "name": "bc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query aggregation of union: compilation",
            "value": 6.479,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.28 irGeneration=1.51 irPasses.noThrowInference=0.0126 irPasses.exceptionRegionPreparation=0.0582 backend=1.39 other=0.285"
          },
          {
            "name": "bc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling left outer join: compilation",
            "value": 81.891,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=42.8 irGeneration=23.1 irPasses.noThrowInference=0.127 irPasses.exceptionRegionPreparation=0.869 backend=13.2 other=1.27"
          },
          {
            "name": "bc query tumbling left outer join: execution",
            "value": 91,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling full outer join: compilation",
            "value": 80.241,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=42.3 irGeneration=22.8 irPasses.noThrowInference=0.123 irPasses.exceptionRegionPreparation=0.87 backend=13 other=1.24"
          },
          {
            "name": "bc query tumbling full outer join: execution",
            "value": 103,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding right outer join: compilation",
            "value": 80.341,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.9 irGeneration=23.3 irPasses.noThrowInference=0.123 irPasses.exceptionRegionPreparation=0.896 backend=13.1 other=1.28"
          },
          {
            "name": "bc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding inner join: compilation",
            "value": 49.426,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=28.2 irGeneration=11.1 irPasses.noThrowInference=0.0703 irPasses.exceptionRegionPreparation=0.565 backend=8.73 other=0.774"
          },
          {
            "name": "bc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested join quoted identifiers: compilation",
            "value": 46.498,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=26.4 irGeneration=10.5 irPasses.noThrowInference=0.0638 irPasses.exceptionRegionPreparation=0.53 backend=8.19 other=0.715"
          },
          {
            "name": "bc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark scan: compilation",
            "value": 6.566,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.66 irGeneration=1.43 irPasses.noThrowInference=0.00621 irPasses.exceptionRegionPreparation=0.0309 backend=1.35 other=0.161"
          },
          {
            "name": "tbc query nexmark scan: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q1 map: compilation",
            "value": 3.384,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.95 irGeneration=0.542 irPasses.exceptionRegionPreparation=0.0222 backend=0.737 other=0.122"
          },
          {
            "name": "tbc query nexmark q1 map: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q2 filter: compilation",
            "value": 7.613,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.46 irGeneration=1.6 irPasses.noThrowInference=0.0066 irPasses.exceptionRegionPreparation=0.0319 backend=1.39 other=0.166"
          },
          {
            "name": "tbc query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: compilation",
            "value": 60.507,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=31.6 irGeneration=15.6 irPasses.noThrowInference=0.0783 irPasses.exceptionRegionPreparation=0.596 backend=11.6 other=0.925"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: compilation",
            "value": 172.65,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=92.2 irGeneration=51.2 irPasses.noThrowInference=0.203 irPasses.exceptionRegionPreparation=1.35 backend=25.5 other=1.96"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: execution",
            "value": 25,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: compilation",
            "value": 151.472,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=79.6 irGeneration=44.6 irPasses.noThrowInference=0.186 irPasses.exceptionRegionPreparation=1.34 backend=23.9 other=1.81"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb filter group sum: compilation",
            "value": 14.121,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=9.08 irGeneration=2.28 irPasses.noThrowInference=0.0123 irPasses.exceptionRegionPreparation=0.0362 backend=2.41 other=0.226"
          },
          {
            "name": "tbc query ysb filter group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb varsized filter group count: compilation",
            "value": 14.86,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=9.26 irGeneration=2.97 irPasses.noThrowInference=0.0128 irPasses.exceptionRegionPreparation=0.0365 backend=2.28 other=0.239"
          },
          {
            "name": "tbc query ysb varsized filter group count: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group avg: compilation",
            "value": 20.203,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=12.8 irGeneration=3.61 irPasses.noThrowInference=0.019 irPasses.exceptionRegionPreparation=0.0487 backend=3.41 other=0.257"
          },
          {
            "name": "tbc query lrb sliding group avg: execution",
            "value": 210,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group count: compilation",
            "value": 18.991,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=12.6 irGeneration=2.96 irPasses.noThrowInference=0.0158 irPasses.exceptionRegionPreparation=0.0426 backend=3.09 other=0.246"
          },
          {
            "name": "tbc query lrb sliding group count: execution",
            "value": 120,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: compilation",
            "value": 14.762,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=9.59 irGeneration=2.3 irPasses.noThrowInference=0.0128 irPasses.exceptionRegionPreparation=0.0363 backend=2.46 other=0.211"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: compilation",
            "value": 21.718,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=13.3 irGeneration=3.9 irPasses.noThrowInference=0.0225 irPasses.exceptionRegionPreparation=0.055 backend=4.12 other=0.262"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs range filter: compilation",
            "value": 7.577,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4.35 irGeneration=1.67 irPasses.noThrowInference=0.0069 irPasses.exceptionRegionPreparation=0.0341 backend=1.41 other=0.164"
          },
          {
            "name": "tbc query debs range filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs union: compilation",
            "value": 6.666,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.54 irGeneration=1.23 irPasses.noThrowInference=0.011 irPasses.exceptionRegionPreparation=0.0563 backend=1.59 other=0.222"
          },
          {
            "name": "tbc query debs union: execution",
            "value": 12,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query wide arithmetic expression: compilation",
            "value": 4.104,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.46 irGeneration=0.702 irPasses.exceptionRegionPreparation=0.0258 backend=0.762 other=0.13"
          },
          {
            "name": "tbc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested maps: compilation",
            "value": 4.737,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.86 irGeneration=0.794 irPasses.exceptionRegionPreparation=0.0236 backend=0.906 other=0.139"
          },
          {
            "name": "tbc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query round all integer widths: compilation",
            "value": 10.292,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.84 irGeneration=1.56 irPasses.noThrowInference=0.00713 irPasses.exceptionRegionPreparation=0.0372 backend=1.6 other=0.169"
          },
          {
            "name": "tbc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query string concat: compilation",
            "value": 6.45,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.76 irGeneration=1.26 irPasses.noThrowInference=0.00632 irPasses.exceptionRegionPreparation=0.0368 backend=1.21 other=0.159"
          },
          {
            "name": "tbc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query filter on string concat: compilation",
            "value": 5.65,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.15 irGeneration=1.2 irPasses.noThrowInference=0.0058 irPasses.exceptionRegionPreparation=0.0246 backend=1.08 other=0.149"
          },
          {
            "name": "tbc query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query varsized in list filter: compilation",
            "value": 4.501,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.57 irGeneration=0.892 irPasses.noThrowInference=0.00527 irPasses.exceptionRegionPreparation=0.0248 backend=0.89 other=0.142"
          },
          {
            "name": "tbc query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested json scan: compilation",
            "value": 3.635,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.87 irGeneration=0.774 irPasses.exceptionRegionPreparation=0.0254 backend=0.805 other=0.137"
          },
          {
            "name": "tbc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query widest schema scan: compilation",
            "value": 24386.751,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.73e+04 irGeneration=6.98e+03 irPasses.noThrowInference=0.549 irPasses.exceptionRegionPreparation=1.32 backend=64.9 other=3.98"
          },
          {
            "name": "tbc query widest schema scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc query tumbling all aggregates: compilation",
            "value": 16.449,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.93 irGeneration=3.81 irPasses.noThrowInference=0.0183 irPasses.exceptionRegionPreparation=0.104 backend=3.28 other=0.277"
          },
          {
            "name": "tbc query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling median of expression: compilation",
            "value": 12.536,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.73 irGeneration=2.95 irPasses.noThrowInference=0.0147 irPasses.exceptionRegionPreparation=0.096 backend=2.45 other=0.265"
          },
          {
            "name": "tbc query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding group count: compilation",
            "value": 9.798,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.47 irGeneration=2.08 irPasses.noThrowInference=0.0102 irPasses.exceptionRegionPreparation=0.032 backend=2 other=0.199"
          },
          {
            "name": "tbc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query aggregation of union: compilation",
            "value": 6.714,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.28 irGeneration=1.5 irPasses.noThrowInference=0.012 irPasses.exceptionRegionPreparation=0.0529 backend=1.62 other=0.259"
          },
          {
            "name": "tbc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling left outer join: compilation",
            "value": 83.442,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.9 irGeneration=23.1 irPasses.noThrowInference=0.117 irPasses.exceptionRegionPreparation=0.863 backend=15.9 other=1.2"
          },
          {
            "name": "tbc query tumbling left outer join: execution",
            "value": 62,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling full outer join: compilation",
            "value": 83.564,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=42.6 irGeneration=23.1 irPasses.noThrowInference=0.117 irPasses.exceptionRegionPreparation=0.875 backend=15.7 other=1.22"
          },
          {
            "name": "tbc query tumbling full outer join: execution",
            "value": 70,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding right outer join: compilation",
            "value": 84.239,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=42.4 irGeneration=23.3 irPasses.noThrowInference=0.13 irPasses.exceptionRegionPreparation=0.867 backend=15.9 other=1.26"
          },
          {
            "name": "tbc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding inner join: compilation",
            "value": 51.445,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=28.4 irGeneration=11.3 irPasses.noThrowInference=0.067 irPasses.exceptionRegionPreparation=0.544 backend=10.4 other=0.751"
          },
          {
            "name": "tbc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested join quoted identifiers: compilation",
            "value": 48.406,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=26.6 irGeneration=10.5 irPasses.noThrowInference=0.0617 irPasses.exceptionRegionPreparation=0.511 backend=9.78 other=0.697"
          },
          {
            "name": "tbc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query medical cast filter: compilation",
            "value": 58.7,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=41.6 irGeneration=10.6 irPasses.noThrowInference=0.0401 irPasses.exceptionRegionPreparation=0.102 backend=5.57 other=0.47"
          },
          {
            "name": "tbc query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark scan: compilation",
            "value": 7.132,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.67 irGeneration=1.42 irPasses.noThrowInference=0.00615 irPasses.exceptionRegionPreparation=0.0305 backend=1.79 other=0.16"
          },
          {
            "name": "tbc-jit query nexmark scan: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q1 map: compilation",
            "value": 3.76,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.97 irGeneration=0.545 irPasses.exceptionRegionPreparation=0.0228 backend=1.1 other=0.123"
          },
          {
            "name": "tbc-jit query nexmark q1 map: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: compilation",
            "value": 8.037,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.41 irGeneration=1.59 irPasses.noThrowInference=0.00702 irPasses.exceptionRegionPreparation=0.0324 backend=1.78 other=0.166"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: compilation",
            "value": 61.823,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=32.2 irGeneration=15.5 irPasses.noThrowInference=0.0753 irPasses.exceptionRegionPreparation=0.592 backend=13.2 other=0.887"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: execution",
            "value": 19,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: compilation",
            "value": 175.575,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=91.4 irGeneration=52.1 irPasses.noThrowInference=0.217 irPasses.exceptionRegionPreparation=1.47 backend=28.2 other=2.11"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: execution",
            "value": 23,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: compilation",
            "value": 150.961,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=78.1 irGeneration=43.7 irPasses.noThrowInference=0.179 irPasses.exceptionRegionPreparation=1.31 backend=25.8 other=1.77"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb filter group sum: compilation",
            "value": 14.709,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=9.18 irGeneration=2.34 irPasses.noThrowInference=0.0127 irPasses.exceptionRegionPreparation=0.0363 backend=2.93 other=0.226"
          },
          {
            "name": "tbc-jit query ysb filter group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: compilation",
            "value": 15.556,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=9.35 irGeneration=3.06 irPasses.noThrowInference=0.0128 irPasses.exceptionRegionPreparation=0.0365 backend=2.75 other=0.244"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: compilation",
            "value": 20.684,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=12.8 irGeneration=3.6 irPasses.noThrowInference=0.0192 irPasses.exceptionRegionPreparation=0.0491 backend=3.99 other=0.26"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: execution",
            "value": 147,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group count: compilation",
            "value": 19.814,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=12.8 irGeneration=2.97 irPasses.noThrowInference=0.0155 irPasses.exceptionRegionPreparation=0.0429 backend=3.66 other=0.253"
          },
          {
            "name": "tbc-jit query lrb sliding group count: execution",
            "value": 104,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: compilation",
            "value": 15.089,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=9.53 irGeneration=2.3 irPasses.noThrowInference=0.0126 irPasses.exceptionRegionPreparation=0.0358 backend=2.98 other=0.22"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: compilation",
            "value": 21.905,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=13 irGeneration=3.77 irPasses.noThrowInference=0.023 irPasses.exceptionRegionPreparation=0.0561 backend=4.77 other=0.256"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs range filter: compilation",
            "value": 7.988,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4.36 irGeneration=1.61 irPasses.noThrowInference=0.00682 irPasses.exceptionRegionPreparation=0.0335 backend=1.81 other=0.16"
          },
          {
            "name": "tbc-jit query debs range filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs union: compilation",
            "value": 7.201,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.58 irGeneration=1.26 irPasses.noThrowInference=0.00978 irPasses.exceptionRegionPreparation=0.0525 backend=2.03 other=0.218"
          },
          {
            "name": "tbc-jit query debs union: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: compilation",
            "value": 4.222,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.21 irGeneration=0.71 irPasses.exceptionRegionPreparation=0.0249 backend=1.12 other=0.139"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested maps: compilation",
            "value": 5.142,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.88 irGeneration=0.798 irPasses.exceptionRegionPreparation=0.0246 backend=1.28 other=0.142"
          },
          {
            "name": "tbc-jit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query round all integer widths: compilation",
            "value": 10.806,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.98 irGeneration=1.56 irPasses.noThrowInference=0.00733 irPasses.exceptionRegionPreparation=0.0384 backend=2.01 other=0.169"
          },
          {
            "name": "tbc-jit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query string concat: compilation",
            "value": 6.946,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.82 irGeneration=1.26 irPasses.noThrowInference=0.00645 irPasses.exceptionRegionPreparation=0.0355 backend=1.65 other=0.16"
          },
          {
            "name": "tbc-jit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query filter on string concat: compilation",
            "value": 6.072,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.24 irGeneration=1.24 irPasses.noThrowInference=0.00579 irPasses.exceptionRegionPreparation=0.0246 backend=1.45 other=0.155"
          },
          {
            "name": "tbc-jit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query varsized in list filter: compilation",
            "value": 4.781,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.48 irGeneration=0.868 irPasses.noThrowInference=0.00501 irPasses.exceptionRegionPreparation=0.0251 backend=1.26 other=0.141"
          },
          {
            "name": "tbc-jit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested json scan: compilation",
            "value": 3.986,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.89 irGeneration=0.742 irPasses.exceptionRegionPreparation=0.0254 backend=1.19 other=0.129"
          },
          {
            "name": "tbc-jit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query widest schema scan: compilation",
            "value": 23460.709,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.74e+04 irGeneration=6.03e+03 irPasses.noThrowInference=0.534 irPasses.exceptionRegionPreparation=1.29 backend=60.5 other=3.6"
          },
          {
            "name": "tbc-jit query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: compilation",
            "value": 17.202,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.92 irGeneration=3.88 irPasses.noThrowInference=0.0175 irPasses.exceptionRegionPreparation=0.103 backend=3.87 other=0.296"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling median of expression: compilation",
            "value": 13.392,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.94 irGeneration=3.06 irPasses.noThrowInference=0.0147 irPasses.exceptionRegionPreparation=0.0935 backend=2.99 other=0.26"
          },
          {
            "name": "tbc-jit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding group count: compilation",
            "value": 10.293,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.64 irGeneration=2.08 irPasses.noThrowInference=0.0105 irPasses.exceptionRegionPreparation=0.0313 backend=2.46 other=0.205"
          },
          {
            "name": "tbc-jit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query aggregation of union: compilation",
            "value": 7.167,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.15 irGeneration=1.57 irPasses.noThrowInference=0.0125 irPasses.exceptionRegionPreparation=0.0568 backend=2.14 other=0.247"
          },
          {
            "name": "tbc-jit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling left outer join: compilation",
            "value": 84.866,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.7 irGeneration=23.2 irPasses.noThrowInference=0.136 irPasses.exceptionRegionPreparation=0.893 backend=17.7 other=1.25"
          },
          {
            "name": "tbc-jit query tumbling left outer join: execution",
            "value": 56,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling full outer join: compilation",
            "value": 85.449,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.8 irGeneration=23.5 irPasses.noThrowInference=0.124 irPasses.exceptionRegionPreparation=0.888 backend=17.8 other=1.24"
          },
          {
            "name": "tbc-jit query tumbling full outer join: execution",
            "value": 64,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding right outer join: compilation",
            "value": 84.976,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.8 irGeneration=23.4 irPasses.noThrowInference=0.119 irPasses.exceptionRegionPreparation=0.837 backend=17.6 other=1.22"
          },
          {
            "name": "tbc-jit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding inner join: compilation",
            "value": 52.841,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=28.6 irGeneration=11.2 irPasses.noThrowInference=0.0718 irPasses.exceptionRegionPreparation=0.541 backend=12 other=0.743"
          },
          {
            "name": "tbc-jit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: compilation",
            "value": 49.189,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=26.5 irGeneration=10.4 irPasses.noThrowInference=0.0617 irPasses.exceptionRegionPreparation=0.51 backend=11 other=0.688"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query medical cast filter: compilation",
            "value": 60.555,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=42.2 irGeneration=10.7 irPasses.noThrowInference=0.0367 irPasses.exceptionRegionPreparation=0.0993 backend=6.36 other=0.481"
          },
          {
            "name": "tbc-jit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark scan: compilation",
            "value": 203.082,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.65 irGeneration=1.42 irPasses.noThrowInference=0.00613 irPasses.exceptionRegionPreparation=0.0305 cpp.loweringFromIR=1.47 cpp.compile=196 other=0.178"
          },
          {
            "name": "cpp query nexmark scan: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q1 map: compilation",
            "value": 146.048,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.99 irGeneration=0.547 irPasses.exceptionRegionPreparation=0.0224 cpp.loweringFromIR=0.802 cpp.compile=143 other=0.166"
          },
          {
            "name": "cpp query nexmark q1 map: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q2 filter: compilation",
            "value": 208.503,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.51 irGeneration=1.59 irPasses.noThrowInference=0.0067 irPasses.exceptionRegionPreparation=0.032 cpp.loweringFromIR=1.55 cpp.compile=200 other=0.233"
          },
          {
            "name": "cpp query nexmark q2 filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: compilation",
            "value": 1427.946,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=31.8 irGeneration=15.5 irPasses.noThrowInference=0.0747 irPasses.exceptionRegionPreparation=0.57 cpp.loweringFromIR=11.3 cpp.compile=1.37e+03 backend=0.0215 other=1.11"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: execution",
            "value": 13,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: compilation",
            "value": 2584.148,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=91 irGeneration=50.3 irPasses.noThrowInference=0.206 irPasses.exceptionRegionPreparation=1.41 cpp.loweringFromIR=26.6 cpp.compile=2.41e+03 backend=0.0123 other=2.25"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: execution",
            "value": 13,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: compilation",
            "value": 2328.38,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=78.4 irGeneration=43.9 irPasses.noThrowInference=0.178 irPasses.exceptionRegionPreparation=1.31 cpp.loweringFromIR=23.4 cpp.compile=2.18e+03 backend=0.0115 other=1.95"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb filter group sum: compilation",
            "value": 328.902,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=9.1 irGeneration=2.27 irPasses.noThrowInference=0.012 irPasses.exceptionRegionPreparation=0.0359 cpp.loweringFromIR=2.45 cpp.compile=315 backend=0.00683 other=0.246"
          },
          {
            "name": "cpp query ysb filter group sum: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb varsized filter group count: compilation",
            "value": 323.245,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=9.36 irGeneration=3.01 irPasses.noThrowInference=0.013 irPasses.exceptionRegionPreparation=0.0366 cpp.loweringFromIR=2.31 cpp.compile=308 backend=0.00656 other=0.29"
          },
          {
            "name": "cpp query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group avg: compilation",
            "value": 407.502,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=13.1 irGeneration=3.61 irPasses.noThrowInference=0.0193 irPasses.exceptionRegionPreparation=0.0491 cpp.loweringFromIR=3.52 cpp.compile=387 backend=0.00712 other=0.299"
          },
          {
            "name": "cpp query lrb sliding group avg: execution",
            "value": 97,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group count: compilation",
            "value": 371.173,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=13 irGeneration=3.02 irPasses.noThrowInference=0.0157 irPasses.exceptionRegionPreparation=0.0422 cpp.loweringFromIR=3.26 cpp.compile=352 backend=0.00677 other=0.276"
          },
          {
            "name": "cpp query lrb sliding group count: execution",
            "value": 53,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: compilation",
            "value": 334.318,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=9.74 irGeneration=2.32 irPasses.noThrowInference=0.0126 irPasses.exceptionRegionPreparation=0.0364 cpp.loweringFromIR=2.57 cpp.compile=319 backend=0.00665 other=0.294"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: compilation",
            "value": 462.502,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=13.2 irGeneration=3.77 irPasses.noThrowInference=0.021 irPasses.exceptionRegionPreparation=0.0565 cpp.loweringFromIR=4.1 cpp.compile=441 backend=0.00719 other=0.302"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs range filter: compilation",
            "value": 204.793,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=4.46 irGeneration=1.6 irPasses.noThrowInference=0.00645 irPasses.exceptionRegionPreparation=0.0329 cpp.loweringFromIR=1.52 cpp.compile=197 other=0.229"
          },
          {
            "name": "cpp query debs range filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs union: compilation",
            "value": 365.107,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.54 irGeneration=1.24 irPasses.noThrowInference=0.00977 irPasses.exceptionRegionPreparation=0.0515 cpp.loweringFromIR=1.69 cpp.compile=358 backend=0.00999 other=0.334"
          },
          {
            "name": "cpp query debs union: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query wide arithmetic expression: compilation",
            "value": 147.455,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.15 irGeneration=0.696 irPasses.exceptionRegionPreparation=0.0241 cpp.loweringFromIR=0.813 cpp.compile=144 other=0.149"
          },
          {
            "name": "cpp query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested maps: compilation",
            "value": 165.437,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.92 irGeneration=0.802 irPasses.exceptionRegionPreparation=0.0237 cpp.loweringFromIR=1.07 cpp.compile=160 other=0.179"
          },
          {
            "name": "cpp query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query round all integer widths: compilation",
            "value": 247.614,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.95 irGeneration=1.53 irPasses.noThrowInference=0.00712 irPasses.exceptionRegionPreparation=0.037 cpp.loweringFromIR=1.72 cpp.compile=237 other=0.242"
          },
          {
            "name": "cpp query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query string concat: compilation",
            "value": 196.655,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.74 irGeneration=1.29 irPasses.noThrowInference=0.00633 irPasses.exceptionRegionPreparation=0.0352 cpp.loweringFromIR=1.34 cpp.compile=190 other=0.184"
          },
          {
            "name": "cpp query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query filter on string concat: compilation",
            "value": 166.14,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=3.17 irGeneration=1.21 irPasses.noThrowInference=0.00586 irPasses.exceptionRegionPreparation=0.0269 cpp.loweringFromIR=1.17 cpp.compile=160 other=0.166"
          },
          {
            "name": "cpp query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query varsized in list filter: compilation",
            "value": 158.758,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.54 irGeneration=0.877 irPasses.noThrowInference=0.00518 irPasses.exceptionRegionPreparation=0.0258 cpp.loweringFromIR=0.952 cpp.compile=154 other=0.183"
          },
          {
            "name": "cpp query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested json scan: compilation",
            "value": 160.964,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.97 irGeneration=0.755 irPasses.exceptionRegionPreparation=0.0262 cpp.loweringFromIR=0.862 cpp.compile=157 other=0.154"
          },
          {
            "name": "cpp query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query widest schema scan: compilation",
            "value": 29216.162,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.73e+04 irGeneration=7.02e+03 irPasses.noThrowInference=0.533 irPasses.exceptionRegionPreparation=1.34 cpp.loweringFromIR=53.8 cpp.compile=4.81e+03 backend=0.0148 other=4.72"
          },
          {
            "name": "cpp query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "cpp query tumbling all aggregates: compilation",
            "value": 432.191,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=9 irGeneration=3.9 irPasses.noThrowInference=0.018 irPasses.exceptionRegionPreparation=0.104 cpp.loweringFromIR=3.5 cpp.compile=415 backend=0.00731 other=0.343"
          },
          {
            "name": "cpp query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling median of expression: compilation",
            "value": 368.748,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=7.18 irGeneration=3.09 irPasses.noThrowInference=0.0145 irPasses.exceptionRegionPreparation=0.0938 cpp.loweringFromIR=2.56 cpp.compile=356 backend=0.00657 other=0.314"
          },
          {
            "name": "cpp query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding group count: compilation",
            "value": 288.108,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.68 irGeneration=2.14 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.033 cpp.loweringFromIR=2.02 cpp.compile=278 backend=0.00707 other=0.245"
          },
          {
            "name": "cpp query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query aggregation of union: compilation",
            "value": 439.131,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3.26 irGeneration=1.48 irPasses.noThrowInference=0.0133 irPasses.exceptionRegionPreparation=0.0611 cpp.loweringFromIR=1.73 cpp.compile=432 backend=0.0138 other=0.346"
          },
          {
            "name": "cpp query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling left outer join: compilation",
            "value": 1724.059,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.7 irGeneration=22.7 irPasses.noThrowInference=0.117 irPasses.exceptionRegionPreparation=0.851 cpp.loweringFromIR=16.4 cpp.compile=1.64e+03 backend=0.0119 other=1.38"
          },
          {
            "name": "cpp query tumbling left outer join: execution",
            "value": 27,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling full outer join: compilation",
            "value": 1745.81,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=41.5 irGeneration=23.2 irPasses.noThrowInference=0.118 irPasses.exceptionRegionPreparation=0.875 cpp.loweringFromIR=16.6 cpp.compile=1.66e+03 backend=0.012 other=1.47"
          },
          {
            "name": "cpp query tumbling full outer join: execution",
            "value": 30,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding right outer join: compilation",
            "value": 1736.062,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=42.8 irGeneration=23.9 irPasses.noThrowInference=0.121 irPasses.exceptionRegionPreparation=0.864 cpp.loweringFromIR=16.5 cpp.compile=1.65e+03 backend=0.0116 other=1.44"
          },
          {
            "name": "cpp query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding inner join: compilation",
            "value": 1217.927,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=27.8 irGeneration=11.4 irPasses.noThrowInference=0.0661 irPasses.exceptionRegionPreparation=0.544 cpp.loweringFromIR=10.9 cpp.compile=1.16e+03 backend=0.0117 other=0.87"
          },
          {
            "name": "cpp query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested join quoted identifiers: compilation",
            "value": 1162.98,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=26.4 irGeneration=10.5 irPasses.noThrowInference=0.0671 irPasses.exceptionRegionPreparation=0.509 cpp.loweringFromIR=10.1 cpp.compile=1.11e+03 backend=0.0109 other=0.85"
          },
          {
            "name": "cpp query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query medical cast filter: compilation",
            "value": 632.077,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=41.6 irGeneration=10.6 irPasses.noThrowInference=0.0392 irPasses.exceptionRegionPreparation=0.0996 cpp.loweringFromIR=6.04 cpp.compile=573 other=0.531"
          },
          {
            "name": "cpp query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: compilation",
            "value": 87.047,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds\npasses tracing=3.68 irGeneration=1.4 irPasses.noThrowInference=0.00619 irPasses.exceptionRegionPreparation=0.0303 asmjit.compile=3.52 mlir.loweringFromIR=3.09 mlir.pipeline=10.2 llvm.optimizerBuild=0.00502 jit.codegen=43.2 jit.compile=63.1 other=0.769"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: execution",
            "value": 78,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: compilation",
            "value": 49.985,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=2.06 irGeneration=0.534 irPasses.exceptionRegionPreparation=0.0228 asmjit.compile=1.88 mlir.loweringFromIR=1.98 mlir.pipeline=6.31 jit.codegen=22.7 jit.compile=35.5 other=0.596"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: execution",
            "value": 45,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: compilation",
            "value": 91.458,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds\npasses tracing=4.73 irGeneration=1.57 irPasses.noThrowInference=0.00687 irPasses.exceptionRegionPreparation=0.032 asmjit.compile=3.73 mlir.loweringFromIR=3.27 mlir.pipeline=10.8 llvm.optimizerBuild=0.0053 jit.codegen=44.6 jit.compile=65.3 other=0.775"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: execution",
            "value": 81,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 1379.789,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=37.2 irGeneration=15.6 irPasses.noThrowInference=0.0894 irPasses.exceptionRegionPreparation=0.592 asmjit.compile=37 mlir.loweringFromIR=54.9 mlir.pipeline=285 llvm.optimizerBuild=0.044 jit.codegen=499 jit.compile=928 other=7.08"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: execution",
            "value": 362,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: compilation",
            "value": 1742.074,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds\npasses tracing=99.6 irGeneration=53.7 irPasses.noThrowInference=0.238 irPasses.exceptionRegionPreparation=1.51 asmjit.compile=153 mlir.loweringFromIR=81.8 mlir.pipeline=380 llvm.optimizerBuild=0.0277 jit.codegen=543 jit.compile=940 other=12.1"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: execution",
            "value": 844,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1584.594,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds\npasses tracing=87.4 irGeneration=46.5 irPasses.noThrowInference=0.207 irPasses.exceptionRegionPreparation=1.44 asmjit.compile=130 mlir.loweringFromIR=74.5 mlir.pipeline=349 llvm.optimizerBuild=0.0278 jit.codegen=505 jit.compile=884 other=11.1"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: execution",
            "value": 709,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: compilation",
            "value": 159.988,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=8.82 irGeneration=2.2 irPasses.noThrowInference=0.0126 irPasses.exceptionRegionPreparation=0.0356 asmjit.compile=4.98 mlir.loweringFromIR=5.12 mlir.pipeline=14.9 llvm.optimizerBuild=0.0102 jit.codegen=69.2 jit.compile=120 other=1.5"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: execution",
            "value": 94,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: compilation",
            "value": 159.977,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds\npasses tracing=9.27 irGeneration=3 irPasses.noThrowInference=0.0134 irPasses.exceptionRegionPreparation=0.0364 asmjit.compile=4.78 mlir.loweringFromIR=4.6 mlir.pipeline=14.7 llvm.optimizerBuild=0.0097 jit.codegen=69.4 jit.compile=120 other=1.3"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: execution",
            "value": 91,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: compilation",
            "value": 227.458,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=12.6 irGeneration=3.58 irPasses.noThrowInference=0.0182 irPasses.exceptionRegionPreparation=0.0496 asmjit.compile=7.43 mlir.loweringFromIR=9.24 mlir.pipeline=28.2 llvm.optimizerBuild=0.0121 jit.codegen=84.3 jit.compile=163 other=1.52"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: execution",
            "value": 136,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: compilation",
            "value": 222.704,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds\npasses tracing=12.8 irGeneration=3.07 irPasses.noThrowInference=0.0163 irPasses.exceptionRegionPreparation=0.0431 asmjit.compile=5.79 mlir.loweringFromIR=8.07 mlir.pipeline=24.6 llvm.optimizerBuild=0.0116 jit.codegen=86.2 jit.compile=164 other=1.44"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: execution",
            "value": 136,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: compilation",
            "value": 166.231,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds\npasses tracing=9.39 irGeneration=2.3 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.0367 asmjit.compile=5.39 mlir.loweringFromIR=6.82 mlir.pipeline=15.3 llvm.optimizerBuild=0.00959 jit.codegen=72.3 jit.compile=123 other=1.38"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: execution",
            "value": 97,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: compilation",
            "value": 233.87,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds\npasses tracing=13 irGeneration=3.74 irPasses.noThrowInference=0.0226 irPasses.exceptionRegionPreparation=0.0552 asmjit.compile=9.32 mlir.loweringFromIR=9.36 mlir.pipeline=24.5 llvm.optimizerBuild=0.0103 jit.codegen=103 jit.compile=169 other=1.75"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: execution",
            "value": 113,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: compilation",
            "value": 91.657,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds\npasses tracing=4.67 irGeneration=1.72 irPasses.noThrowInference=0.00673 irPasses.exceptionRegionPreparation=0.0327 asmjit.compile=3.85 mlir.loweringFromIR=3.23 mlir.pipeline=10.6 llvm.optimizerBuild=0.00566 jit.codegen=44.6 jit.compile=66 other=0.8"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: execution",
            "value": 81,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: compilation",
            "value": 147.867,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds\npasses tracing=3.92 irGeneration=1.3 irPasses.noThrowInference=0.0112 irPasses.exceptionRegionPreparation=0.0591 asmjit.compile=3.91 mlir.loweringFromIR=5.61 mlir.pipeline=18.8 llvm.optimizerBuild=0.0154 jit.codegen=67.4 jit.compile=109 other=1.6"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: execution",
            "value": 51,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: compilation",
            "value": 56.337,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds\npasses tracing=2.25 irGeneration=0.715 irPasses.exceptionRegionPreparation=0.029 asmjit.compile=1.94 mlir.loweringFromIR=1.99 mlir.pipeline=6.05 jit.codegen=27.8 jit.compile=41.7 other=0.622"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: execution",
            "value": 51,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: compilation",
            "value": 63.96,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds\npasses tracing=3.13 irGeneration=0.793 irPasses.exceptionRegionPreparation=0.0237 asmjit.compile=2.38 mlir.loweringFromIR=2.24 mlir.pipeline=6.98 llvm.optimizerBuild=0.00543 jit.codegen=31.2 jit.compile=46.8 other=0.658"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: execution",
            "value": 57,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: compilation",
            "value": 105.946,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds\npasses tracing=6.66 irGeneration=1.54 irPasses.noThrowInference=0.00704 irPasses.exceptionRegionPreparation=0.0371 asmjit.compile=4.45 mlir.loweringFromIR=3.93 mlir.pipeline=12.7 llvm.optimizerBuild=0.0051 jit.codegen=49.1 jit.compile=74.5 other=0.825"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: execution",
            "value": 93,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: compilation",
            "value": 79.258,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=3.76 irGeneration=1.26 irPasses.noThrowInference=0.00624 irPasses.exceptionRegionPreparation=0.035 asmjit.compile=3.15 mlir.loweringFromIR=2.9 mlir.pipeline=9.79 llvm.optimizerBuild=0.00505 jit.codegen=38.6 jit.compile=56.4 other=0.727"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: execution",
            "value": 70,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: compilation",
            "value": 68.062,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds\npasses tracing=3.13 irGeneration=1.2 irPasses.noThrowInference=0.00583 irPasses.exceptionRegionPreparation=0.0249 asmjit.compile=2.67 mlir.loweringFromIR=2.59 mlir.pipeline=7.88 jit.codegen=32.3 jit.compile=48.5 other=0.704"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: execution",
            "value": 61,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: compilation",
            "value": 62.478,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds\npasses tracing=2.47 irGeneration=0.878 irPasses.noThrowInference=0.0051 irPasses.exceptionRegionPreparation=0.026 asmjit.compile=2.29 mlir.loweringFromIR=2.23 mlir.pipeline=6.9 llvm.optimizerBuild=0.00501 jit.codegen=30.2 jit.compile=45.8 other=0.646"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: execution",
            "value": 57,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: compilation",
            "value": 61.213,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds\npasses tracing=2.13 irGeneration=0.775 irPasses.exceptionRegionPreparation=0.0254 asmjit.compile=2.25 mlir.loweringFromIR=2.05 mlir.pipeline=6.52 jit.codegen=31.7 jit.compile=45.8 other=0.615"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: execution",
            "value": 56,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: compilation",
            "value": 31257.181,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds\npasses tracing=1.74e+04 irGeneration=9.44e+03 irPasses.noThrowInference=0.573 irPasses.exceptionRegionPreparation=1.43 asmjit.compile=503 mlir.loweringFromIR=134 mlir.pipeline=387 llvm.optimizerBuild=0.00839 jit.codegen=2.65e+03 jit.compile=3.37e+03 other=20.6"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: execution",
            "value": 3715,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: compilation",
            "value": 232.564,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds\npasses tracing=8.73 irGeneration=3.87 irPasses.noThrowInference=0.0198 irPasses.exceptionRegionPreparation=0.102 asmjit.compile=8.19 mlir.loweringFromIR=7.22 mlir.pipeline=22.5 llvm.optimizerBuild=0.00909 jit.codegen=109 jit.compile=178 other=1.56"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: execution",
            "value": 104,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: compilation",
            "value": 209.481,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds\npasses tracing=6.59 irGeneration=2.93 irPasses.noThrowInference=0.0145 irPasses.exceptionRegionPreparation=0.0939 asmjit.compile=6.13 mlir.loweringFromIR=5.72 mlir.pipeline=18.7 llvm.optimizerBuild=0.00955 jit.codegen=104 jit.compile=165 other=1.45"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: execution",
            "value": 98,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: compilation",
            "value": 139.51,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds\npasses tracing=5.3 irGeneration=2.04 irPasses.noThrowInference=0.0106 irPasses.exceptionRegionPreparation=0.0321 asmjit.compile=3.95 mlir.loweringFromIR=4.11 mlir.pipeline=11.9 llvm.optimizerBuild=0.00985 jit.codegen=61.7 jit.compile=108 other=1.25"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: execution",
            "value": 81,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: compilation",
            "value": 218.405,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds\npasses tracing=3.96 irGeneration=1.54 irPasses.noThrowInference=0.0143 irPasses.exceptionRegionPreparation=0.0703 asmjit.compile=4.66 mlir.loweringFromIR=6.2 mlir.pipeline=20.8 llvm.optimizerBuild=0.0242 jit.codegen=102 jit.compile=174 other=2.19"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: execution",
            "value": 54,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: compilation",
            "value": 1268.499,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=46.6 irGeneration=22.8 irPasses.noThrowInference=0.12 irPasses.exceptionRegionPreparation=0.901 asmjit.compile=67.7 mlir.loweringFromIR=52.9 mlir.pipeline=267 llvm.optimizerBuild=0.0243 jit.codegen=462 jit.compile=795 other=7.28"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: execution",
            "value": 640,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: compilation",
            "value": 1293.361,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=46.9 irGeneration=23.1 irPasses.noThrowInference=0.123 irPasses.exceptionRegionPreparation=0.892 asmjit.compile=69.3 mlir.loweringFromIR=53.1 mlir.pipeline=267 llvm.optimizerBuild=0.0261 jit.codegen=466 jit.compile=820 other=7.15"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: execution",
            "value": 626,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: compilation",
            "value": 1274.413,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=47.8 irGeneration=24.1 irPasses.noThrowInference=0.133 irPasses.exceptionRegionPreparation=0.922 asmjit.compile=72.3 mlir.loweringFromIR=53.4 mlir.pipeline=262 llvm.optimizerBuild=0.0252 jit.codegen=464 jit.compile=800 other=7.41"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: execution",
            "value": 635,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: compilation",
            "value": 829.678,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds\npasses tracing=32.2 irGeneration=11 irPasses.noThrowInference=0.0687 irPasses.exceptionRegionPreparation=0.57 asmjit.compile=34.3 mlir.loweringFromIR=37.5 mlir.pipeline=150 llvm.optimizerBuild=0.025 jit.codegen=273 jit.compile=556 other=4.75"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: execution",
            "value": 281,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: compilation",
            "value": 793.504,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds\npasses tracing=30.6 irGeneration=10.6 irPasses.noThrowInference=0.0711 irPasses.exceptionRegionPreparation=0.562 asmjit.compile=33.2 mlir.loweringFromIR=35.7 mlir.pipeline=134 llvm.optimizerBuild=0.0238 jit.codegen=274 jit.compile=541 other=4.46"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: execution",
            "value": 246,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: compilation",
            "value": 272.858,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=41.8 irGeneration=10.6 irPasses.noThrowInference=0.0387 irPasses.exceptionRegionPreparation=0.101 asmjit.compile=20.8 mlir.loweringFromIR=11.6 mlir.pipeline=42.6 llvm.optimizerBuild=0.00784 jit.codegen=93 jit.compile=141 other=2"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: execution",
            "value": 198,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir suite compilation: total",
            "value": 166326.784,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation: median per pipeline",
            "value": 60.857,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: backend.totalMs",
            "value": 124966.598,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: frontend.totalMs",
            "value": 40309.097,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irGeneration.ms",
            "value": 14240.303,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 75.658,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.noThrowInference.ms",
            "value": 13.92,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.totalMs",
            "value": 92.605,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.codegen.ms",
            "value": 70216.573,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.compile.ms",
            "value": 102474.967,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: llvm.optimizerBuild.ms",
            "value": 4.212,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.loweringFromIR.ms",
            "value": 4205.887,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.pipeline.ms",
            "value": 17602.133,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: tracing.ms",
            "value": 25935.332,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite execution: geometric mean per query",
            "value": 1.415,
            "unit": "ms",
            "extra": "383 queries"
          },
          {
            "name": "mlir suite execution: benchmark_small/ geometric mean",
            "value": 3.601,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "mlir suite execution: bug/ geometric mean",
            "value": 1.817,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "mlir suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "10 queries"
          },
          {
            "name": "mlir suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "33 queries"
          },
          {
            "name": "mlir suite execution: function/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "100 queries"
          },
          {
            "name": "mlir suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "mlir suite execution: inference/ geometric mean",
            "value": 3.224,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "mlir suite execution: operator/ geometric mean",
            "value": 1.266,
            "unit": "ms",
            "extra": "117 queries"
          },
          {
            "name": "mlir suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "mlir suite execution: regression/ geometric mean",
            "value": 1.294,
            "unit": "ms",
            "extra": "12 queries"
          },
          {
            "name": "mlir suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: sources/ geometric mean",
            "value": 11.472,
            "unit": "ms",
            "extra": "24 queries"
          },
          {
            "name": "mlir suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "asmjit suite compilation: total",
            "value": 45207.772,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation: median per pipeline",
            "value": 5.599,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: asmjit.compile.ms",
            "value": 9038.594,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: backend.totalMs",
            "value": 9040.925,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: frontend.totalMs",
            "value": 36027.259,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irGeneration.ms",
            "value": 10202.266,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 74.124,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.noThrowInference.ms",
            "value": 13.891,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.totalMs",
            "value": 90.937,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: tracing.ms",
            "value": 25692.342,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite execution: geometric mean per query",
            "value": 1.621,
            "unit": "ms",
            "extra": "257 queries"
          },
          {
            "name": "asmjit suite execution: benchmark_small/ geometric mean",
            "value": 3.187,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "asmjit suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "asmjit suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "asmjit suite execution: function/ geometric mean",
            "value": 1.059,
            "unit": "ms",
            "extra": "75 queries"
          },
          {
            "name": "asmjit suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "asmjit suite execution: inference/ geometric mean",
            "value": 2.991,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "asmjit suite execution: operator/ geometric mean",
            "value": 1.37,
            "unit": "ms",
            "extra": "67 queries"
          },
          {
            "name": "asmjit suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "asmjit suite execution: regression/ geometric mean",
            "value": 1.468,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "asmjit suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "asmjit suite execution: sources/ geometric mean",
            "value": 49.4,
            "unit": "ms",
            "extra": "15 queries"
          },
          {
            "name": "asmjit suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "tbc suite compilation: total",
            "value": 42781.463,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation: median per pipeline",
            "value": 4.86,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: backend.totalMs",
            "value": 2116.843,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: frontend.totalMs",
            "value": 40536.753,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irGeneration.ms",
            "value": 14571.853,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 76.23,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.noThrowInference.ms",
            "value": 17.441,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.totalMs",
            "value": 96.475,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: tracing.ms",
            "value": 25820.948,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite execution: geometric mean per query",
            "value": 1.695,
            "unit": "ms",
            "extra": "289 queries"
          },
          {
            "name": "tbc suite execution: benchmark_small/ geometric mean",
            "value": 6.471,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "tbc suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "tbc suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "tbc suite execution: formatter/ geometric mean",
            "value": 1.193,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "tbc suite execution: function/ geometric mean",
            "value": 1.009,
            "unit": "ms",
            "extra": "81 queries"
          },
          {
            "name": "tbc suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "tbc suite execution: inference/ geometric mean",
            "value": 3.751,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "22 queries"
          },
          {
            "name": "tbc suite execution: operator/ geometric mean",
            "value": 1.368,
            "unit": "ms",
            "extra": "86 queries"
          },
          {
            "name": "tbc suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "tbc suite execution: regression/ geometric mean",
            "value": 1.717,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "tbc suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "tbc suite execution: sources/ geometric mean",
            "value": 21.639,
            "unit": "ms",
            "extra": "19 queries"
          },
          {
            "name": "tbc suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "cpp suite compilation: total",
            "value": 276345.295,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation: median per pipeline",
            "value": 156.83,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: backend.totalMs",
            "value": 234842.776,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.compile.ms",
            "value": 232954.76,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.loweringFromIR.ms",
            "value": 1884.825,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: frontend.totalMs",
            "value": 41343.045,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irGeneration.ms",
            "value": 15370.428,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 72.735,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.noThrowInference.ms",
            "value": 13.806,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.totalMs",
            "value": 89.603,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: tracing.ms",
            "value": 25841.321,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite execution: geometric mean per query",
            "value": 1.542,
            "unit": "ms",
            "extra": "302 queries"
          },
          {
            "name": "cpp suite execution: benchmark_small/ geometric mean",
            "value": 4.126,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "cpp suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "cpp suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "cpp suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "27 queries"
          },
          {
            "name": "cpp suite execution: function/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "74 queries"
          },
          {
            "name": "cpp suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "cpp suite execution: inference/ geometric mean",
            "value": 3.642,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "22 queries"
          },
          {
            "name": "cpp suite execution: operator/ geometric mean",
            "value": 1.313,
            "unit": "ms",
            "extra": "84 queries"
          },
          {
            "name": "cpp suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "9 queries"
          },
          {
            "name": "cpp suite execution: regression/ geometric mean",
            "value": 1.472,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "cpp suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: sources/ geometric mean",
            "value": 14.27,
            "unit": "ms",
            "extra": "22 queries"
          },
          {
            "name": "cpp suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "name": "Philipp Grulich",
            "username": "PhilippGrulich",
            "email": "philippgrulich@hotmail.de"
          },
          "committer": {
            "name": "GitHub",
            "username": "web-flow",
            "email": "noreply@github.com"
          },
          "id": "fbab708e92efc884974f2231e80dea41dc38084b",
          "message": "Fix the NebulaStream job: fmt include, ambiguous memcmp, untimed benchmark queries (#563)",
          "timestamp": "2026-12-11T16:29:00Z",
          "url": "https://github.com/nebulastream/nautilus/commit/fbab708e92efc884974f2231e80dea41dc38084b"
        },
        "date": 1797394066883,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "mlir query nexmark scan: compilation",
            "value": 70.718,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.18 irGeneration=1.24 irPasses.noThrowInference=0.00545 irPasses.exceptionRegionPreparation=0.0231 mlir.loweringFromIR=2.89 mlir.pipeline=8.83 jit.codegen=36.8 jit.compile=53.3 other=0.623"
          },
          {
            "name": "mlir query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q1 map: compilation",
            "value": 41.002,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.84 irGeneration=0.453 irPasses.exceptionRegionPreparation=0.0175 mlir.loweringFromIR=1.82 mlir.pipeline=5.45 jit.codegen=19.8 jit.compile=30.2 other=0.444"
          },
          {
            "name": "mlir query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q2 filter: compilation",
            "value": 73.793,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.94 irGeneration=1.4 irPasses.noThrowInference=0.00572 irPasses.exceptionRegionPreparation=0.0243 mlir.loweringFromIR=3.01 mlir.pipeline=9.48 jit.codegen=37.6 jit.compile=54.5 other=0.634"
          },
          {
            "name": "mlir query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 628.097,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=26.5 irGeneration=12.1 irPasses.noThrowInference=0.0441 irPasses.exceptionRegionPreparation=0.428 mlir.loweringFromIR=23.4 mlir.pipeline=104 llvm.optimizerBuild=0.0198 jit.codegen=268 jit.compile=454 other=4.64"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: compilation",
            "value": 1097.869,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=76.9 irGeneration=40.5 irPasses.noThrowInference=0.117 irPasses.exceptionRegionPreparation=0.878 mlir.loweringFromIR=48.9 mlir.pipeline=228 llvm.optimizerBuild=0.0131 jit.codegen=424 jit.compile=691 other=8.3"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1004.427,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=66.5 irGeneration=35.6 irPasses.noThrowInference=0.106 irPasses.exceptionRegionPreparation=0.844 mlir.loweringFromIR=44.6 mlir.pipeline=207 llvm.optimizerBuild=0.0135 jit.codegen=391 jit.compile=640 other=7.55"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb filter group sum: compilation",
            "value": 128.264,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=7.93 irGeneration=1.54 irPasses.noThrowInference=0.00981 irPasses.exceptionRegionPreparation=0.0282 mlir.loweringFromIR=3.97 mlir.pipeline=13.1 llvm.optimizerBuild=0.00603 jit.codegen=59.5 jit.compile=99.5 other=1.04"
          },
          {
            "name": "mlir query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb varsized filter group count: compilation",
            "value": 128.382,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.35 irGeneration=2.05 irPasses.noThrowInference=0.00966 irPasses.exceptionRegionPreparation=0.0284 mlir.loweringFromIR=3.69 mlir.pipeline=12.8 llvm.optimizerBuild=0.00548 jit.codegen=59.1 jit.compile=98.9 other=1.04"
          },
          {
            "name": "mlir query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group avg: compilation",
            "value": 164.651,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.3 irGeneration=2.76 irPasses.noThrowInference=0.013 irPasses.exceptionRegionPreparation=0.0409 mlir.loweringFromIR=5.48 mlir.pipeline=18.3 llvm.optimizerBuild=0.00646 jit.codegen=71.6 jit.compile=124 other=1.22"
          },
          {
            "name": "mlir query lrb sliding group avg: execution",
            "value": 36,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group count: compilation",
            "value": 163.44,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=10.9 irGeneration=2.24 irPasses.noThrowInference=0.0115 irPasses.exceptionRegionPreparation=0.0359 mlir.loweringFromIR=4.64 mlir.pipeline=15.5 llvm.optimizerBuild=0.00575 jit.codegen=73.1 jit.compile=128 other=1.18"
          },
          {
            "name": "mlir query lrb sliding group count: execution",
            "value": 26,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: compilation",
            "value": 131.546,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.41 irGeneration=1.52 irPasses.noThrowInference=0.00985 irPasses.exceptionRegionPreparation=0.029 mlir.loweringFromIR=3.86 mlir.pipeline=13.4 llvm.optimizerBuild=0.00557 jit.codegen=61.5 jit.compile=102 other=1.08"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: compilation",
            "value": 185.811,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=2.88 irPasses.noThrowInference=0.0156 irPasses.exceptionRegionPreparation=0.0478 mlir.loweringFromIR=6.53 mlir.pipeline=22.2 llvm.optimizerBuild=0.00592 jit.codegen=87 jit.compile=140 other=1.38"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs range filter: compilation",
            "value": 73.094,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.98 irGeneration=1.41 irPasses.noThrowInference=0.00572 irPasses.exceptionRegionPreparation=0.0263 mlir.loweringFromIR=2.97 mlir.pipeline=9.19 jit.codegen=37.6 jit.compile=54.3 other=0.626"
          },
          {
            "name": "mlir query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs union: compilation",
            "value": 89.503,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.17 irGeneration=0.769 irPasses.noThrowInference=0.00767 irPasses.exceptionRegionPreparation=0.0364 mlir.loweringFromIR=3.05 mlir.pipeline=11.2 llvm.optimizerBuild=0.00771 jit.codegen=43.8 jit.compile=68.6 other=1.05"
          },
          {
            "name": "mlir query debs union: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query wide arithmetic expression: compilation",
            "value": 45.711,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.9 irGeneration=0.601 irPasses.exceptionRegionPreparation=0.0206 mlir.loweringFromIR=1.85 mlir.pipeline=5.27 jit.codegen=23.3 jit.compile=34.6 other=0.452"
          },
          {
            "name": "mlir query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested maps: compilation",
            "value": 51.967,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.54 irGeneration=0.7 irPasses.exceptionRegionPreparation=0.0178 mlir.loweringFromIR=2.13 mlir.pipeline=6.04 jit.codegen=26.6 jit.compile=39.3 other=0.483"
          },
          {
            "name": "mlir query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query round all integer widths: compilation",
            "value": 87.23,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.14 irGeneration=1.34 irPasses.noThrowInference=0.0065 irPasses.exceptionRegionPreparation=0.032 mlir.loweringFromIR=3.66 mlir.pipeline=11 jit.codegen=43.2 jit.compile=63.6 other=0.692"
          },
          {
            "name": "mlir query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query string concat: compilation",
            "value": 64.189,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.41 irGeneration=1.08 irPasses.noThrowInference=0.00539 irPasses.exceptionRegionPreparation=0.0264 mlir.loweringFromIR=2.72 mlir.pipeline=8.42 jit.codegen=32.7 jit.compile=47.2 other=0.589"
          },
          {
            "name": "mlir query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query filter on string concat: compilation",
            "value": 55.406,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.78 irGeneration=1.02 irPasses.exceptionRegionPreparation=0.0183 mlir.loweringFromIR=2.37 mlir.pipeline=6.86 jit.codegen=27.7 jit.compile=40.9 other=0.529"
          },
          {
            "name": "mlir query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query varsized in list filter: compilation",
            "value": 50.553,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.17 irGeneration=0.744 irPasses.exceptionRegionPreparation=0.0195 mlir.loweringFromIR=2.11 mlir.pipeline=5.94 jit.codegen=25.4 jit.compile=38.2 other=0.501"
          },
          {
            "name": "mlir query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested json scan: compilation",
            "value": 50.278,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.69 irGeneration=0.657 irPasses.exceptionRegionPreparation=0.0188 mlir.loweringFromIR=1.96 mlir.pipeline=5.73 jit.codegen=27.1 jit.compile=38.8 other=0.492"
          },
          {
            "name": "mlir query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query widest schema scan: compilation",
            "value": 15600.513,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=1.75e+03 irPasses.noThrowInference=0.459 irPasses.exceptionRegionPreparation=1.09 mlir.loweringFromIR=77.4 mlir.pipeline=298 llvm.optimizerBuild=0.00555 jit.codegen=2.17e+03 jit.compile=2.67e+03 other=13.9"
          },
          {
            "name": "mlir query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "mlir query tumbling all aggregates: compilation",
            "value": 185.555,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.76 irGeneration=3 irPasses.noThrowInference=0.0141 irPasses.exceptionRegionPreparation=0.0836 mlir.loweringFromIR=5.86 mlir.pipeline=19.7 llvm.optimizerBuild=0.00591 jit.codegen=91.9 jit.compile=147 other=1.35"
          },
          {
            "name": "mlir query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling median of expression: compilation",
            "value": 167.085,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=5.82 irGeneration=2.33 irPasses.noThrowInference=0.0116 irPasses.exceptionRegionPreparation=0.0751 mlir.loweringFromIR=4.68 mlir.pipeline=16.1 llvm.optimizerBuild=0.00581 jit.codegen=86.3 jit.compile=135 other=1.19"
          },
          {
            "name": "mlir query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding group count: compilation",
            "value": 110.77,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=4.97 irGeneration=1.33 irPasses.noThrowInference=0.0084 irPasses.exceptionRegionPreparation=0.0252 mlir.loweringFromIR=3.19 mlir.pipeline=10.5 llvm.optimizerBuild=0.00555 jit.codegen=52.7 jit.compile=88.5 other=0.907"
          },
          {
            "name": "mlir query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query aggregation of union: compilation",
            "value": 117.283,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.56 irGeneration=0.923 irPasses.noThrowInference=0.00887 irPasses.exceptionRegionPreparation=0.0391 mlir.loweringFromIR=3.1 mlir.pipeline=11.7 llvm.optimizerBuild=0.0104 jit.codegen=57.5 jit.compile=95.6 other=1.27"
          },
          {
            "name": "mlir query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling left outer join: compilation",
            "value": 833.102,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.1 irGeneration=18.1 irPasses.noThrowInference=0.0618 irPasses.exceptionRegionPreparation=0.595 mlir.loweringFromIR=32.6 mlir.pipeline=143 llvm.optimizerBuild=0.0125 jit.codegen=363 jit.compile=596 other=4.94"
          },
          {
            "name": "mlir query tumbling left outer join: execution",
            "value": 12,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling full outer join: compilation",
            "value": 833.257,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=35.9 irGeneration=18.2 irPasses.noThrowInference=0.0601 irPasses.exceptionRegionPreparation=0.596 mlir.loweringFromIR=32.5 mlir.pipeline=142 llvm.optimizerBuild=0.0116 jit.codegen=364 jit.compile=596 other=4.83"
          },
          {
            "name": "mlir query tumbling full outer join: execution",
            "value": 13,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding right outer join: compilation",
            "value": 833.153,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=35.9 irGeneration=18.1 irPasses.noThrowInference=0.0607 irPasses.exceptionRegionPreparation=0.593 mlir.loweringFromIR=32.5 mlir.pipeline=142 llvm.optimizerBuild=0.0121 jit.codegen=364 jit.compile=596 other=4.77"
          },
          {
            "name": "mlir query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding inner join: compilation",
            "value": 528.183,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=24 irGeneration=8.48 irPasses.noThrowInference=0.0391 irPasses.exceptionRegionPreparation=0.412 mlir.loweringFromIR=21.6 mlir.pipeline=92.3 llvm.optimizerBuild=0.0112 jit.codegen=215 jit.compile=376 other=3.49"
          },
          {
            "name": "mlir query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested join quoted identifiers: compilation",
            "value": 506.214,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23.1 irGeneration=8.06 irPasses.noThrowInference=0.0378 irPasses.exceptionRegionPreparation=0.403 mlir.loweringFromIR=20.2 mlir.pipeline=85.6 llvm.optimizerBuild=0.011 jit.codegen=207 jit.compile=363 other=3.35"
          },
          {
            "name": "mlir query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query medical cast filter: compilation",
            "value": 210.818,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.4 irGeneration=8.82 irPasses.noThrowInference=0.0204 irPasses.exceptionRegionPreparation=0.0872 mlir.loweringFromIR=9.04 mlir.pipeline=37 jit.codegen=78 jit.compile=117 other=1.48"
          },
          {
            "name": "mlir query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark scan: compilation",
            "value": 7.896,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.14 irGeneration=1.25 irPasses.noThrowInference=0.00555 irPasses.exceptionRegionPreparation=0.0254 asmjit.compile=3.26 backend=0.0438 other=0.126"
          },
          {
            "name": "asmjit query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q1 map: compilation",
            "value": 4.014,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.69 irGeneration=0.468 irPasses.exceptionRegionPreparation=0.0177 asmjit.compile=1.69 backend=0.0434 other=0.098"
          },
          {
            "name": "asmjit query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q2 filter: compilation",
            "value": 9.035,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.95 irGeneration=1.4 irPasses.noThrowInference=0.00572 irPasses.exceptionRegionPreparation=0.0239 asmjit.compile=3.47 backend=0.0425 other=0.138"
          },
          {
            "name": "asmjit query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: compilation",
            "value": 68.393,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=26.3 irGeneration=11.8 irPasses.noThrowInference=0.0434 irPasses.exceptionRegionPreparation=0.421 asmjit.compile=29.1 backend=0.0568 other=0.644"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: compilation",
            "value": 266.178,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=78.9 irGeneration=41.5 irPasses.noThrowInference=0.118 irPasses.exceptionRegionPreparation=0.862 asmjit.compile=142 backend=0.0723 other=1.48"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: compilation",
            "value": 221.781,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=67.4 irGeneration=36.1 irPasses.noThrowInference=0.103 irPasses.exceptionRegionPreparation=0.82 asmjit.compile=115 backend=0.0732 other=1.37"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb filter group sum: compilation",
            "value": 14.184,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=7.84 irGeneration=1.76 irPasses.noThrowInference=0.00981 irPasses.exceptionRegionPreparation=0.0277 asmjit.compile=4.29 backend=0.0431 other=0.169"
          },
          {
            "name": "asmjit query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb varsized filter group count: compilation",
            "value": 14.814,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.04 irGeneration=2.33 irPasses.noThrowInference=0.00937 irPasses.exceptionRegionPreparation=0.0279 asmjit.compile=4.19 backend=0.0427 other=0.177"
          },
          {
            "name": "asmjit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group avg: compilation",
            "value": 20.881,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.1 irGeneration=3.02 irPasses.noThrowInference=0.0127 irPasses.exceptionRegionPreparation=0.0409 asmjit.compile=6.44 backend=0.0451 other=0.186"
          },
          {
            "name": "asmjit query lrb sliding group avg: execution",
            "value": 51,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group count: compilation",
            "value": 18.68,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=10.9 irGeneration=2.41 irPasses.noThrowInference=0.0116 irPasses.exceptionRegionPreparation=0.035 asmjit.compile=5.09 backend=0.0433 other=0.173"
          },
          {
            "name": "asmjit query lrb sliding group count: execution",
            "value": 33,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: compilation",
            "value": 15.027,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.33 irGeneration=1.77 irPasses.noThrowInference=0.0103 irPasses.exceptionRegionPreparation=0.0282 asmjit.compile=4.64 backend=0.0441 other=0.164"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: compilation",
            "value": 22.72,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.3 irGeneration=3.13 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.047 asmjit.compile=7.93 backend=0.0451 other=0.202"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs range filter: compilation",
            "value": 8.804,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.81 irGeneration=1.42 irPasses.noThrowInference=0.00589 irPasses.exceptionRegionPreparation=0.0258 asmjit.compile=3.38 backend=0.0432 other=0.13"
          },
          {
            "name": "asmjit query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs union: compilation",
            "value": 7.152,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.11 irGeneration=0.827 irPasses.noThrowInference=0.00734 irPasses.exceptionRegionPreparation=0.0365 asmjit.compile=2.96 backend=0.0469 other=0.17"
          },
          {
            "name": "asmjit query debs union: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query wide arithmetic expression: compilation",
            "value": 4.528,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=2.01 irGeneration=0.6 irPasses.exceptionRegionPreparation=0.0211 asmjit.compile=1.71 backend=0.0418 other=0.103"
          },
          {
            "name": "asmjit query nested maps: compilation",
            "value": 5.556,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.5 irGeneration=0.677 irPasses.exceptionRegionPreparation=0.0174 asmjit.compile=2.19 backend=0.0442 other=0.106"
          },
          {
            "name": "asmjit query round all integer widths: compilation",
            "value": 11.724,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.1 irGeneration=1.35 irPasses.noThrowInference=0.00642 irPasses.exceptionRegionPreparation=0.0298 asmjit.compile=4.06 backend=0.045 other=0.138"
          },
          {
            "name": "asmjit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query string concat: compilation",
            "value": 7.5,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.34 irGeneration=1.07 irPasses.noThrowInference=0.00538 irPasses.exceptionRegionPreparation=0.0263 asmjit.compile=2.91 backend=0.0439 other=0.131"
          },
          {
            "name": "asmjit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query filter on string concat: compilation",
            "value": 6.461,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.74 irGeneration=1.01 irPasses.exceptionRegionPreparation=0.0185 asmjit.compile=2.47 backend=0.0437 other=0.114"
          },
          {
            "name": "asmjit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query varsized in list filter: compilation",
            "value": 5.341,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.26 irGeneration=0.737 irPasses.exceptionRegionPreparation=0.02 asmjit.compile=2.15 backend=0.043 other=0.109"
          },
          {
            "name": "asmjit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested json scan: compilation",
            "value": 4.503,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.54 irGeneration=0.665 irPasses.exceptionRegionPreparation=0.0186 asmjit.compile=2.11 backend=0.0422 other=0.106"
          },
          {
            "name": "asmjit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query widest schema scan: compilation",
            "value": 13059.805,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=1.76e+03 irPasses.noThrowInference=0.44 irPasses.exceptionRegionPreparation=1.1 asmjit.compile=519 backend=0.0765 other=3.56"
          },
          {
            "name": "asmjit query widest schema scan: execution",
            "value": 31,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "asmjit query tumbling all aggregates: compilation",
            "value": 18.408,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.64 irGeneration=3.25 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.08 asmjit.compile=7.13 backend=0.0456 other=0.207"
          },
          {
            "name": "asmjit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling median of expression: compilation",
            "value": 14.102,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=5.78 irGeneration=2.47 irPasses.noThrowInference=0.0109 irPasses.exceptionRegionPreparation=0.0724 asmjit.compile=5.47 backend=0.0448 other=0.197"
          },
          {
            "name": "asmjit query sliding group count: compilation",
            "value": 9.995,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=4.71 irGeneration=1.6 irPasses.noThrowInference=0.00863 irPasses.exceptionRegionPreparation=0.0247 asmjit.compile=3.46 backend=0.0459 other=0.152"
          },
          {
            "name": "asmjit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query aggregation of union: compilation",
            "value": 7.105,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.71 irGeneration=0.989 irPasses.noThrowInference=0.00845 irPasses.exceptionRegionPreparation=0.0394 asmjit.compile=3.09 backend=0.0474 other=0.197"
          },
          {
            "name": "asmjit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling left outer join: compilation",
            "value": 114.289,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=35.9 irGeneration=18 irPasses.noThrowInference=0.0614 irPasses.exceptionRegionPreparation=0.6 asmjit.compile=58.9 backend=0.0599 other=0.819"
          },
          {
            "name": "asmjit query tumbling left outer join: execution",
            "value": 15,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling full outer join: compilation",
            "value": 114.939,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=35.7 irGeneration=18 irPasses.noThrowInference=0.0598 irPasses.exceptionRegionPreparation=0.594 asmjit.compile=59.5 backend=0.0589 other=0.821"
          },
          {
            "name": "asmjit query tumbling full outer join: execution",
            "value": 17,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding right outer join: compilation",
            "value": 115.33,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=35.9 irGeneration=18.1 irPasses.noThrowInference=0.0594 irPasses.exceptionRegionPreparation=0.592 asmjit.compile=59.2 backend=0.0615 other=0.82"
          },
          {
            "name": "asmjit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding inner join: compilation",
            "value": 56.749,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=23.4 irGeneration=8.22 irPasses.noThrowInference=0.038 irPasses.exceptionRegionPreparation=0.403 asmjit.compile=24 backend=0.0508 other=0.516"
          },
          {
            "name": "asmjit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested join quoted identifiers: compilation",
            "value": 55.25,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=22.3 irGeneration=8.07 irPasses.noThrowInference=0.037 irPasses.exceptionRegionPreparation=0.41 asmjit.compile=24 backend=0.0512 other=0.502"
          },
          {
            "name": "asmjit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query medical cast filter: compilation",
            "value": 65.925,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.6 irGeneration=8.88 irPasses.noThrowInference=0.0204 irPasses.exceptionRegionPreparation=0.0881 asmjit.compile=19.9 backend=0.0568 other=0.312"
          },
          {
            "name": "asmjit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark scan: compilation",
            "value": 5.364,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.12 irGeneration=1.24 irPasses.noThrowInference=0.00555 irPasses.exceptionRegionPreparation=0.0232 backend=0.832 other=0.121"
          },
          {
            "name": "bc query nexmark scan: execution",
            "value": 9,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q1 map: compilation",
            "value": 2.672,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.65 irGeneration=0.462 irPasses.exceptionRegionPreparation=0.0175 backend=0.434 other=0.0985"
          },
          {
            "name": "bc query nexmark q1 map: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: compilation",
            "value": 49.364,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=28.4 irGeneration=12.9 irPasses.noThrowInference=0.0421 irPasses.exceptionRegionPreparation=0.433 backend=7.11 other=0.616"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: execution",
            "value": 35,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join: compilation",
            "value": 137.737,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=78.4 irGeneration=41.6 irPasses.noThrowInference=0.118 irPasses.exceptionRegionPreparation=0.878 backend=15.4 other=1.4"
          },
          {
            "name": "bc query nexmark q8 tumbling join: execution",
            "value": 34,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: compilation",
            "value": 119.954,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=67.6 irGeneration=36 irPasses.noThrowInference=0.103 irPasses.exceptionRegionPreparation=0.813 backend=14.1 other=1.28"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: execution",
            "value": 9,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query lrb sliding group count: compilation",
            "value": 15.874,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=2.44 irPasses.noThrowInference=0.0114 irPasses.exceptionRegionPreparation=0.0352 backend=1.86 other=0.172"
          },
          {
            "name": "bc query lrb sliding group count: execution",
            "value": 232,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: compilation",
            "value": 17.665,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.8 irGeneration=3.16 irPasses.noThrowInference=0.0153 irPasses.exceptionRegionPreparation=0.0465 backend=2.44 other=0.188"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query debs union: compilation",
            "value": 5.526,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.38 irGeneration=0.959 irPasses.noThrowInference=0.00721 irPasses.exceptionRegionPreparation=0.0346 backend=0.947 other=0.165"
          },
          {
            "name": "bc query debs union: execution",
            "value": 17,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query wide arithmetic expression: compilation",
            "value": 3.16,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.99 irGeneration=0.591 irPasses.exceptionRegionPreparation=0.0205 backend=0.456 other=0.105"
          },
          {
            "name": "bc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested maps: compilation",
            "value": 3.94,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.53 irGeneration=0.69 irPasses.exceptionRegionPreparation=0.0177 backend=0.575 other=0.116"
          },
          {
            "name": "bc query round all integer widths: compilation",
            "value": 8.724,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.13 irGeneration=1.36 irPasses.noThrowInference=0.00632 irPasses.exceptionRegionPreparation=0.0295 backend=1.03 other=0.14"
          },
          {
            "name": "bc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query string concat: compilation",
            "value": 5.359,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.36 irGeneration=1.08 irPasses.noThrowInference=0.00509 irPasses.exceptionRegionPreparation=0.0265 backend=0.761 other=0.128"
          },
          {
            "name": "bc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested json scan: compilation",
            "value": 2.849,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.55 irGeneration=0.638 irPasses.exceptionRegionPreparation=0.0207 backend=0.515 other=0.106"
          },
          {
            "name": "bc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding group count: compilation",
            "value": 8.098,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.07 irGeneration=1.64 irPasses.noThrowInference=0.00847 irPasses.exceptionRegionPreparation=0.0246 backend=1.17 other=0.157"
          },
          {
            "name": "bc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query aggregation of union: compilation",
            "value": 5.248,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.88 irGeneration=1.15 irPasses.noThrowInference=0.00851 irPasses.exceptionRegionPreparation=0.039 backend=0.955 other=0.204"
          },
          {
            "name": "bc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling left outer join: compilation",
            "value": 67.227,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.2 irGeneration=19 irPasses.noThrowInference=0.0603 irPasses.exceptionRegionPreparation=0.605 backend=9.58 other=0.769"
          },
          {
            "name": "bc query tumbling left outer join: execution",
            "value": 86,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling full outer join: compilation",
            "value": 66.962,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37 irGeneration=18.9 irPasses.noThrowInference=0.0624 irPasses.exceptionRegionPreparation=0.594 backend=9.58 other=0.764"
          },
          {
            "name": "bc query tumbling full outer join: execution",
            "value": 98,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding right outer join: compilation",
            "value": 67.071,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.1 irGeneration=19 irPasses.noThrowInference=0.0627 irPasses.exceptionRegionPreparation=0.613 backend=9.58 other=0.786"
          },
          {
            "name": "bc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding inner join: compilation",
            "value": 42.208,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=25.3 irGeneration=9.4 irPasses.noThrowInference=0.0388 irPasses.exceptionRegionPreparation=0.42 backend=6.55 other=0.499"
          },
          {
            "name": "bc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested join quoted identifiers: compilation",
            "value": 39.619,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23.8 irGeneration=8.71 irPasses.noThrowInference=0.0371 irPasses.exceptionRegionPreparation=0.405 backend=6.16 other=0.484"
          },
          {
            "name": "bc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark scan: compilation",
            "value": 5.57,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.19 irGeneration=1.24 irPasses.noThrowInference=0.00537 irPasses.exceptionRegionPreparation=0.023 backend=0.993 other=0.127"
          },
          {
            "name": "tbc query nexmark scan: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q1 map: compilation",
            "value": 2.773,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.66 irGeneration=0.47 irPasses.exceptionRegionPreparation=0.0175 backend=0.524 other=0.0997"
          },
          {
            "name": "tbc query nexmark q1 map: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q2 filter: compilation",
            "value": 6.516,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.89 irGeneration=1.39 irPasses.noThrowInference=0.00565 irPasses.exceptionRegionPreparation=0.0241 backend=1.03 other=0.128"
          },
          {
            "name": "tbc query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: compilation",
            "value": 51.194,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=28.5 irGeneration=13 irPasses.noThrowInference=0.0421 irPasses.exceptionRegionPreparation=0.431 backend=8.56 other=0.587"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: compilation",
            "value": 141.329,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=79 irGeneration=41.4 irPasses.noThrowInference=0.116 irPasses.exceptionRegionPreparation=0.858 backend=18.2 other=1.36"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: compilation",
            "value": 123.162,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=68.1 irGeneration=36.1 irPasses.noThrowInference=0.101 irPasses.exceptionRegionPreparation=0.823 backend=16.8 other=1.26"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb filter group sum: compilation",
            "value": 11.99,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.28 irGeneration=1.8 irPasses.noThrowInference=0.00952 irPasses.exceptionRegionPreparation=0.0286 backend=1.73 other=0.163"
          },
          {
            "name": "tbc query ysb filter group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb varsized filter group count: compilation",
            "value": 12.647,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.41 irGeneration=2.35 irPasses.noThrowInference=0.0092 irPasses.exceptionRegionPreparation=0.0277 backend=1.68 other=0.178"
          },
          {
            "name": "tbc query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group avg: compilation",
            "value": 17.205,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=3.03 irPasses.noThrowInference=0.0129 irPasses.exceptionRegionPreparation=0.0404 backend=2.47 other=0.185"
          },
          {
            "name": "tbc query lrb sliding group avg: execution",
            "value": 255,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group count: compilation",
            "value": 16.174,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.2 irGeneration=2.49 irPasses.noThrowInference=0.0115 irPasses.exceptionRegionPreparation=0.035 backend=2.21 other=0.172"
          },
          {
            "name": "tbc query lrb sliding group count: execution",
            "value": 144,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: compilation",
            "value": 12.431,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.68 irGeneration=1.8 irPasses.noThrowInference=0.00995 irPasses.exceptionRegionPreparation=0.0283 backend=1.77 other=0.166"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: compilation",
            "value": 18.065,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.7 irGeneration=3.14 irPasses.noThrowInference=0.0149 irPasses.exceptionRegionPreparation=0.0464 backend=2.98 other=0.19"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs range filter: compilation",
            "value": 6.512,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.87 irGeneration=1.41 irPasses.noThrowInference=0.00566 irPasses.exceptionRegionPreparation=0.0262 backend=1.04 other=0.132"
          },
          {
            "name": "tbc query debs range filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs union: compilation",
            "value": 5.717,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.44 irGeneration=0.948 irPasses.noThrowInference=0.00736 irPasses.exceptionRegionPreparation=0.0365 backend=1.1 other=0.166"
          },
          {
            "name": "tbc query debs union: execution",
            "value": 12,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query wide arithmetic expression: compilation",
            "value": 3.212,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.93 irGeneration=0.586 irPasses.exceptionRegionPreparation=0.0217 backend=0.555 other=0.107"
          },
          {
            "name": "tbc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested maps: compilation",
            "value": 3.97,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.49 irGeneration=0.689 irPasses.exceptionRegionPreparation=0.0175 backend=0.671 other=0.105"
          },
          {
            "name": "tbc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query round all integer widths: compilation",
            "value": 8.752,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6 irGeneration=1.35 irPasses.noThrowInference=0.00645 irPasses.exceptionRegionPreparation=0.03 backend=1.18 other=0.13"
          },
          {
            "name": "tbc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query string concat: compilation",
            "value": 5.372,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.25 irGeneration=1.08 irPasses.noThrowInference=0.00518 irPasses.exceptionRegionPreparation=0.0262 backend=0.896 other=0.122"
          },
          {
            "name": "tbc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query filter on string concat: compilation",
            "value": 4.809,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.84 irGeneration=1.03 irPasses.exceptionRegionPreparation=0.0184 backend=0.789 other=0.123"
          },
          {
            "name": "tbc query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query varsized in list filter: compilation",
            "value": 3.711,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.2 irGeneration=0.739 irPasses.exceptionRegionPreparation=0.02 backend=0.644 other=0.111"
          },
          {
            "name": "tbc query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested json scan: compilation",
            "value": 3.107,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.72 irGeneration=0.656 irPasses.exceptionRegionPreparation=0.0187 backend=0.59 other=0.109"
          },
          {
            "name": "tbc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query widest schema scan: compilation",
            "value": 12625.257,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=1.74e+03 irPasses.noThrowInference=0.459 irPasses.exceptionRegionPreparation=1.19 backend=35.1 other=3.59"
          },
          {
            "name": "tbc query widest schema scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc query tumbling all aggregates: compilation",
            "value": 13.851,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.85 irGeneration=3.27 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.0823 backend=2.38 other=0.2"
          },
          {
            "name": "tbc query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling median of expression: compilation",
            "value": 10.582,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=5.99 irGeneration=2.54 irPasses.noThrowInference=0.0109 irPasses.exceptionRegionPreparation=0.0719 backend=1.78 other=0.192"
          },
          {
            "name": "tbc query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding group count: compilation",
            "value": 8.367,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.09 irGeneration=1.63 irPasses.noThrowInference=0.00834 irPasses.exceptionRegionPreparation=0.0254 backend=1.44 other=0.155"
          },
          {
            "name": "tbc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query aggregation of union: compilation",
            "value": 5.465,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.91 irGeneration=1.16 irPasses.noThrowInference=0.00828 irPasses.exceptionRegionPreparation=0.0389 backend=1.13 other=0.192"
          },
          {
            "name": "tbc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling left outer join: compilation",
            "value": 69.425,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.5 irGeneration=19.1 irPasses.noThrowInference=0.059 irPasses.exceptionRegionPreparation=0.601 backend=11.4 other=0.741"
          },
          {
            "name": "tbc query tumbling left outer join: execution",
            "value": 63,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling full outer join: compilation",
            "value": 69.442,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.5 irGeneration=19.1 irPasses.noThrowInference=0.0591 irPasses.exceptionRegionPreparation=0.595 backend=11.5 other=0.74"
          },
          {
            "name": "tbc query tumbling full outer join: execution",
            "value": 72,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding right outer join: compilation",
            "value": 69.677,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.7 irGeneration=19.1 irPasses.noThrowInference=0.0615 irPasses.exceptionRegionPreparation=0.593 backend=11.5 other=0.735"
          },
          {
            "name": "tbc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding inner join: compilation",
            "value": 43.576,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=25.5 irGeneration=9.4 irPasses.noThrowInference=0.0381 irPasses.exceptionRegionPreparation=0.425 backend=7.65 other=0.482"
          },
          {
            "name": "tbc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested join quoted identifiers: compilation",
            "value": 40.85,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=24.1 irGeneration=8.72 irPasses.noThrowInference=0.0377 irPasses.exceptionRegionPreparation=0.402 backend=7.25 other=0.463"
          },
          {
            "name": "tbc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query medical cast filter: compilation",
            "value": 50.085,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.7 irGeneration=8.86 irPasses.noThrowInference=0.0202 irPasses.exceptionRegionPreparation=0.0872 backend=4.14 other=0.321"
          },
          {
            "name": "tbc query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark scan: compilation",
            "value": 5.93,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.18 irGeneration=1.24 irPasses.noThrowInference=0.00527 irPasses.exceptionRegionPreparation=0.0231 backend=1.36 other=0.13"
          },
          {
            "name": "tbc-jit query nexmark scan: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q1 map: compilation",
            "value": 3.153,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.69 irGeneration=0.458 irPasses.exceptionRegionPreparation=0.0176 backend=0.86 other=0.0973"
          },
          {
            "name": "tbc-jit query nexmark q1 map: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: compilation",
            "value": 6.87,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.92 irGeneration=1.39 irPasses.noThrowInference=0.0056 irPasses.exceptionRegionPreparation=0.0243 backend=1.37 other=0.126"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: compilation",
            "value": 52.439,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=28.4 irGeneration=13.2 irPasses.noThrowInference=0.0428 irPasses.exceptionRegionPreparation=0.442 backend=9.66 other=0.608"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: execution",
            "value": 18,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: compilation",
            "value": 142.712,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=78.8 irGeneration=41.5 irPasses.noThrowInference=0.116 irPasses.exceptionRegionPreparation=0.858 backend=20 other=1.36"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: execution",
            "value": 19,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: compilation",
            "value": 125.182,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=68.5 irGeneration=36.1 irPasses.noThrowInference=0.102 irPasses.exceptionRegionPreparation=0.839 backend=18.4 other=1.22"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb filter group sum: compilation",
            "value": 12.318,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.16 irGeneration=1.78 irPasses.noThrowInference=0.0095 irPasses.exceptionRegionPreparation=0.0279 backend=2.17 other=0.163"
          },
          {
            "name": "tbc-jit query ysb filter group sum: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: compilation",
            "value": 13.143,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.48 irGeneration=2.36 irPasses.noThrowInference=0.00942 irPasses.exceptionRegionPreparation=0.0279 backend=2.07 other=0.181"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: compilation",
            "value": 17.836,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=3.01 irPasses.noThrowInference=0.0128 irPasses.exceptionRegionPreparation=0.0403 backend=2.97 other=0.185"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: execution",
            "value": 156,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group count: compilation",
            "value": 16.792,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=2.45 irPasses.noThrowInference=0.0115 irPasses.exceptionRegionPreparation=0.0358 backend=2.74 other=0.171"
          },
          {
            "name": "tbc-jit query lrb sliding group count: execution",
            "value": 103,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: compilation",
            "value": 12.862,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.65 irGeneration=1.79 irPasses.noThrowInference=0.0102 irPasses.exceptionRegionPreparation=0.0284 backend=2.23 other=0.158"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: compilation",
            "value": 18.601,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.7 irGeneration=3.13 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.047 backend=3.53 other=0.188"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs range filter: compilation",
            "value": 6.832,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.86 irGeneration=1.42 irPasses.noThrowInference=0.00596 irPasses.exceptionRegionPreparation=0.0255 backend=1.4 other=0.13"
          },
          {
            "name": "tbc-jit query debs range filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs union: compilation",
            "value": 5.967,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.31 irGeneration=0.972 irPasses.noThrowInference=0.00721 irPasses.exceptionRegionPreparation=0.0364 backend=1.48 other=0.166"
          },
          {
            "name": "tbc-jit query debs union: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: compilation",
            "value": 3.531,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.93 irGeneration=0.586 irPasses.exceptionRegionPreparation=0.0211 backend=0.881 other=0.106"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested maps: compilation",
            "value": 4.448,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.62 irGeneration=0.688 irPasses.exceptionRegionPreparation=0.0175 backend=1 other=0.11"
          },
          {
            "name": "tbc-jit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query round all integer widths: compilation",
            "value": 9.115,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.05 irGeneration=1.34 irPasses.noThrowInference=0.00677 irPasses.exceptionRegionPreparation=0.0301 backend=1.54 other=0.131"
          },
          {
            "name": "tbc-jit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query string concat: compilation",
            "value": 5.782,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.31 irGeneration=1.08 irPasses.noThrowInference=0.0053 irPasses.exceptionRegionPreparation=0.0268 backend=1.25 other=0.127"
          },
          {
            "name": "tbc-jit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query filter on string concat: compilation",
            "value": 5.098,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.77 irGeneration=1.03 irPasses.exceptionRegionPreparation=0.0184 backend=1.12 other=0.118"
          },
          {
            "name": "tbc-jit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query varsized in list filter: compilation",
            "value": 4.099,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.27 irGeneration=0.725 irPasses.exceptionRegionPreparation=0.0198 backend=0.975 other=0.115"
          },
          {
            "name": "tbc-jit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested json scan: compilation",
            "value": 3.251,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.55 irGeneration=0.643 irPasses.exceptionRegionPreparation=0.0186 backend=0.916 other=0.105"
          },
          {
            "name": "tbc-jit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query widest schema scan: compilation",
            "value": 12530.186,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=1.74e+03 irPasses.noThrowInference=0.438 irPasses.exceptionRegionPreparation=1.1 backend=38.3 other=3.4"
          },
          {
            "name": "tbc-jit query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: compilation",
            "value": 14.506,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.07 irGeneration=3.25 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.081 backend=2.87 other=0.206"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling median of expression: compilation",
            "value": 11.132,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.12 irGeneration=2.52 irPasses.noThrowInference=0.0116 irPasses.exceptionRegionPreparation=0.0731 backend=2.22 other=0.21"
          },
          {
            "name": "tbc-jit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding group count: compilation",
            "value": 8.78,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.08 irGeneration=1.63 irPasses.noThrowInference=0.00841 irPasses.exceptionRegionPreparation=0.0247 backend=1.87 other=0.15"
          },
          {
            "name": "tbc-jit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query aggregation of union: compilation",
            "value": 5.907,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.98 irGeneration=1.16 irPasses.noThrowInference=0.00865 irPasses.exceptionRegionPreparation=0.0403 backend=1.51 other=0.19"
          },
          {
            "name": "tbc-jit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling left outer join: compilation",
            "value": 70.974,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.3 irGeneration=19.1 irPasses.noThrowInference=0.0612 irPasses.exceptionRegionPreparation=0.602 backend=12.9 other=0.756"
          },
          {
            "name": "tbc-jit query tumbling left outer join: execution",
            "value": 51,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling full outer join: compilation",
            "value": 70.677,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.1 irGeneration=19.2 irPasses.noThrowInference=0.0597 irPasses.exceptionRegionPreparation=0.598 backend=13 other=0.74"
          },
          {
            "name": "tbc-jit query tumbling full outer join: execution",
            "value": 58,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding right outer join: compilation",
            "value": 70.533,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.3 irGeneration=19.1 irPasses.noThrowInference=0.0599 irPasses.exceptionRegionPreparation=0.594 backend=12.9 other=0.745"
          },
          {
            "name": "tbc-jit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding inner join: compilation",
            "value": 44.393,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=25.4 irGeneration=9.42 irPasses.noThrowInference=0.0399 irPasses.exceptionRegionPreparation=0.42 backend=8.75 other=0.498"
          },
          {
            "name": "tbc-jit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: compilation",
            "value": 41.489,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23.7 irGeneration=8.68 irPasses.noThrowInference=0.0383 irPasses.exceptionRegionPreparation=0.401 backend=8.23 other=0.459"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query medical cast filter: compilation",
            "value": 50.892,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.6 irGeneration=8.86 irPasses.noThrowInference=0.0205 irPasses.exceptionRegionPreparation=0.0896 backend=4.82 other=0.31"
          },
          {
            "name": "tbc-jit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark scan: compilation",
            "value": 181.085,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.16 irGeneration=1.25 irPasses.noThrowInference=0.0054 irPasses.exceptionRegionPreparation=0.0233 cpp.loweringFromIR=1.21 cpp.compile=175 other=0.153"
          },
          {
            "name": "cpp query nexmark scan: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q1 map: compilation",
            "value": 132.337,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.72 irGeneration=0.471 irPasses.exceptionRegionPreparation=0.0175 cpp.loweringFromIR=0.659 cpp.compile=129 other=0.159"
          },
          {
            "name": "cpp query nexmark q1 map: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q2 filter: compilation",
            "value": 185.559,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.89 irGeneration=1.4 irPasses.noThrowInference=0.00566 irPasses.exceptionRegionPreparation=0.0242 cpp.loweringFromIR=1.28 cpp.compile=179 other=0.207"
          },
          {
            "name": "cpp query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: compilation",
            "value": 1286.095,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=28.7 irGeneration=12.8 irPasses.noThrowInference=0.0434 irPasses.exceptionRegionPreparation=0.432 cpp.loweringFromIR=9.07 cpp.compile=1.23e+03 backend=0.0181 other=0.789"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: execution",
            "value": 11,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: compilation",
            "value": 2345.068,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=77 irGeneration=40.9 irPasses.noThrowInference=0.116 irPasses.exceptionRegionPreparation=0.853 cpp.loweringFromIR=20.3 cpp.compile=2.2e+03 backend=0.00941 other=1.56"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: compilation",
            "value": 2114.058,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=67.1 irGeneration=35.8 irPasses.noThrowInference=0.105 irPasses.exceptionRegionPreparation=0.82 cpp.loweringFromIR=17.8 cpp.compile=1.99e+03 backend=0.00907 other=1.41"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb filter group sum: compilation",
            "value": 295.311,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.16 irGeneration=1.77 irPasses.noThrowInference=0.0101 irPasses.exceptionRegionPreparation=0.0291 cpp.loweringFromIR=1.98 cpp.compile=283 backend=0.00585 other=0.206"
          },
          {
            "name": "cpp query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb varsized filter group count: compilation",
            "value": 290.501,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.47 irGeneration=2.36 irPasses.noThrowInference=0.0094 irPasses.exceptionRegionPreparation=0.0291 cpp.loweringFromIR=1.89 cpp.compile=277 backend=0.00581 other=0.221"
          },
          {
            "name": "cpp query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group avg: compilation",
            "value": 359.21,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=3.05 irPasses.noThrowInference=0.013 irPasses.exceptionRegionPreparation=0.042 cpp.loweringFromIR=2.88 cpp.compile=342 backend=0.00574 other=0.236"
          },
          {
            "name": "cpp query lrb sliding group avg: execution",
            "value": 98,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group count: compilation",
            "value": 328.362,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.3 irGeneration=2.49 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0362 cpp.loweringFromIR=2.56 cpp.compile=312 backend=0.00568 other=0.211"
          },
          {
            "name": "cpp query lrb sliding group count: execution",
            "value": 44,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: compilation",
            "value": 300.238,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.76 irGeneration=1.81 irPasses.noThrowInference=0.00984 irPasses.exceptionRegionPreparation=0.0289 cpp.loweringFromIR=2.07 cpp.compile=287 backend=0.00576 other=0.252"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: compilation",
            "value": 410.041,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=3.14 irPasses.noThrowInference=0.0157 irPasses.exceptionRegionPreparation=0.0477 cpp.loweringFromIR=3.33 cpp.compile=392 backend=0.00586 other=0.233"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs range filter: compilation",
            "value": 184.275,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.8 irGeneration=1.42 irPasses.noThrowInference=0.0057 irPasses.exceptionRegionPreparation=0.0258 cpp.loweringFromIR=1.26 cpp.compile=178 other=0.205"
          },
          {
            "name": "cpp query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs union: compilation",
            "value": 334.726,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.31 irGeneration=0.983 irPasses.noThrowInference=0.00788 irPasses.exceptionRegionPreparation=0.0389 cpp.loweringFromIR=1.33 cpp.compile=329 backend=0.00845 other=0.282"
          },
          {
            "name": "cpp query debs union: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query wide arithmetic expression: compilation",
            "value": 135.769,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.99 irGeneration=0.602 irPasses.exceptionRegionPreparation=0.0205 cpp.loweringFromIR=0.668 cpp.compile=132 other=0.12"
          },
          {
            "name": "cpp query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested maps: compilation",
            "value": 149.942,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.57 irGeneration=0.686 irPasses.exceptionRegionPreparation=0.0176 cpp.loweringFromIR=0.906 cpp.compile=146 other=0.162"
          },
          {
            "name": "cpp query round all integer widths: compilation",
            "value": 221.964,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.15 irGeneration=1.34 irPasses.noThrowInference=0.0065 irPasses.exceptionRegionPreparation=0.0301 cpp.loweringFromIR=1.46 cpp.compile=213 other=0.209"
          },
          {
            "name": "cpp query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query string concat: compilation",
            "value": 177.377,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.26 irGeneration=1.07 irPasses.noThrowInference=0.00531 irPasses.exceptionRegionPreparation=0.0261 cpp.loweringFromIR=1.12 cpp.compile=172 other=0.141"
          },
          {
            "name": "cpp query filter on string concat: compilation",
            "value": 150.965,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.72 irGeneration=1.04 irPasses.exceptionRegionPreparation=0.0181 cpp.loweringFromIR=0.971 cpp.compile=146 other=0.128"
          },
          {
            "name": "cpp query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query varsized in list filter: compilation",
            "value": 143.499,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.3 irGeneration=0.743 irPasses.exceptionRegionPreparation=0.0197 cpp.loweringFromIR=0.79 cpp.compile=139 other=0.166"
          },
          {
            "name": "cpp query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested json scan: compilation",
            "value": 145.549,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.6 irGeneration=0.653 irPasses.exceptionRegionPreparation=0.0186 cpp.loweringFromIR=0.707 cpp.compile=142 other=0.123"
          },
          {
            "name": "cpp query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query widest schema scan: compilation",
            "value": 17325.32,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=1.75e+03 irPasses.noThrowInference=0.447 irPasses.exceptionRegionPreparation=1.09 cpp.loweringFromIR=38.8 cpp.compile=4.74e+03 other=4"
          },
          {
            "name": "cpp query widest schema scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "cpp query tumbling all aggregates: compilation",
            "value": 383.727,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.85 irGeneration=3.35 irPasses.noThrowInference=0.0146 irPasses.exceptionRegionPreparation=0.0816 cpp.loweringFromIR=2.86 cpp.compile=369 backend=0.00579 other=0.258"
          },
          {
            "name": "cpp query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling median of expression: compilation",
            "value": 331.262,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=5.99 irGeneration=2.58 irPasses.noThrowInference=0.0112 irPasses.exceptionRegionPreparation=0.0739 cpp.loweringFromIR=2.04 cpp.compile=320 backend=0.00591 other=0.241"
          },
          {
            "name": "cpp query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding group count: compilation",
            "value": 260.267,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=4.99 irGeneration=1.63 irPasses.noThrowInference=0.00839 irPasses.exceptionRegionPreparation=0.0253 cpp.loweringFromIR=1.68 cpp.compile=252 backend=0.00558 other=0.19"
          },
          {
            "name": "cpp query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query aggregation of union: compilation",
            "value": 400.848,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.96 irGeneration=1.2 irPasses.noThrowInference=0.00913 irPasses.exceptionRegionPreparation=0.0427 cpp.loweringFromIR=1.31 cpp.compile=395 backend=0.0117 other=0.282"
          },
          {
            "name": "cpp query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling left outer join: compilation",
            "value": 1547.645,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.3 irGeneration=18.5 irPasses.noThrowInference=0.0595 irPasses.exceptionRegionPreparation=0.606 cpp.loweringFromIR=12.8 cpp.compile=1.48e+03 backend=0.00917 other=0.909"
          },
          {
            "name": "cpp query tumbling left outer join: execution",
            "value": 20,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling full outer join: compilation",
            "value": 1549.989,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.3 irGeneration=18.6 irPasses.noThrowInference=0.0604 irPasses.exceptionRegionPreparation=0.604 cpp.loweringFromIR=12.8 cpp.compile=1.48e+03 backend=0.00896 other=0.91"
          },
          {
            "name": "cpp query tumbling full outer join: execution",
            "value": 23,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding right outer join: compilation",
            "value": 1549.458,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.4 irGeneration=18.6 irPasses.noThrowInference=0.0595 irPasses.exceptionRegionPreparation=0.597 cpp.loweringFromIR=12.8 cpp.compile=1.48e+03 backend=0.00925 other=0.915"
          },
          {
            "name": "cpp query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding inner join: compilation",
            "value": 1052.419,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=24.5 irGeneration=9.5 irPasses.noThrowInference=0.0391 irPasses.exceptionRegionPreparation=0.417 cpp.loweringFromIR=8.72 cpp.compile=1.01e+03 backend=0.0088 other=0.621"
          },
          {
            "name": "cpp query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested join quoted identifiers: compilation",
            "value": 1003.775,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23.4 irGeneration=8.69 irPasses.noThrowInference=0.0377 irPasses.exceptionRegionPreparation=0.404 cpp.loweringFromIR=8.08 cpp.compile=963 backend=0.00916 other=0.604"
          },
          {
            "name": "cpp query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query medical cast filter: compilation",
            "value": 549.043,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.8 irGeneration=8.79 irPasses.noThrowInference=0.0198 irPasses.exceptionRegionPreparation=0.0879 cpp.loweringFromIR=4.88 cpp.compile=498 other=0.345"
          },
          {
            "name": "cpp query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: compilation",
            "value": 74.416,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds\npasses tracing=3.21 irGeneration=1.23 irPasses.noThrowInference=0.00543 irPasses.exceptionRegionPreparation=0.0227 asmjit.compile=3.25 mlir.loweringFromIR=2.95 mlir.pipeline=8.86 jit.codegen=36.8 jit.compile=53 other=0.605"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: execution",
            "value": 66,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: compilation",
            "value": 42.848,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.72 irGeneration=0.474 irPasses.exceptionRegionPreparation=0.0175 asmjit.compile=1.7 mlir.loweringFromIR=1.84 mlir.pipeline=5.48 jit.codegen=19.8 jit.compile=30.1 other=0.46"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: execution",
            "value": 39,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: compilation",
            "value": 78.233,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds\npasses tracing=3.91 irGeneration=1.4 irPasses.noThrowInference=0.00574 irPasses.exceptionRegionPreparation=0.0245 asmjit.compile=3.43 mlir.loweringFromIR=3.11 mlir.pipeline=9.48 jit.codegen=37.9 jit.compile=55.1 other=0.626"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: execution",
            "value": 69,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 1126.244,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=33 irGeneration=12.8 irPasses.noThrowInference=0.0473 irPasses.exceptionRegionPreparation=0.444 asmjit.compile=32.1 mlir.loweringFromIR=50.5 mlir.pipeline=229 llvm.optimizerBuild=0.0297 jit.codegen=390 jit.compile=767 other=4.97"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: execution",
            "value": 308,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: compilation",
            "value": 1421.82,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds\npasses tracing=85.6 irGeneration=42.2 irPasses.noThrowInference=0.126 irPasses.exceptionRegionPreparation=0.895 asmjit.compile=148 mlir.loweringFromIR=72.9 mlir.pipeline=312 llvm.optimizerBuild=0.0192 jit.codegen=437 jit.compile=736 other=8.14"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: execution",
            "value": 624,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1285.664,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds\npasses tracing=74.2 irGeneration=36.2 irPasses.noThrowInference=0.106 irPasses.exceptionRegionPreparation=0.857 asmjit.compile=121 mlir.loweringFromIR=65.4 mlir.pipeline=292 llvm.optimizerBuild=0.0179 jit.codegen=401 jit.compile=685 other=6.98"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: execution",
            "value": 574,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: compilation",
            "value": 135.869,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=7.93 irGeneration=1.77 irPasses.noThrowInference=0.0096 irPasses.exceptionRegionPreparation=0.0279 asmjit.compile=4.35 mlir.loweringFromIR=4.75 mlir.pipeline=13.2 llvm.optimizerBuild=0.0063 jit.codegen=59.4 jit.compile=101 other=1.01"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: execution",
            "value": 81,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: compilation",
            "value": 135.163,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds\npasses tracing=8.23 irGeneration=2.32 irPasses.noThrowInference=0.00939 irPasses.exceptionRegionPreparation=0.0276 asmjit.compile=4.22 mlir.loweringFromIR=4.3 mlir.pipeline=12.7 llvm.optimizerBuild=0.00648 jit.codegen=58.7 jit.compile=100 other=0.968"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: execution",
            "value": 78,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: compilation",
            "value": 192.436,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=11.1 irGeneration=3.04 irPasses.noThrowInference=0.0127 irPasses.exceptionRegionPreparation=0.0404 asmjit.compile=6.45 mlir.loweringFromIR=8.47 mlir.pipeline=24.2 llvm.optimizerBuild=0.00718 jit.codegen=72.4 jit.compile=136 other=1.21"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: execution",
            "value": 116,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: compilation",
            "value": 187.676,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds\npasses tracing=11.1 irGeneration=2.51 irPasses.noThrowInference=0.0115 irPasses.exceptionRegionPreparation=0.0371 asmjit.compile=5.08 mlir.loweringFromIR=7.37 mlir.pipeline=20.9 llvm.optimizerBuild=0.00716 jit.codegen=73.8 jit.compile=138 other=1.16"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: execution",
            "value": 116,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: compilation",
            "value": 140.305,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds\npasses tracing=8.38 irGeneration=1.81 irPasses.noThrowInference=0.00961 irPasses.exceptionRegionPreparation=0.0284 asmjit.compile=4.75 mlir.loweringFromIR=6.02 mlir.pipeline=13.3 llvm.optimizerBuild=0.00619 jit.codegen=61.2 jit.compile=103 other=0.996"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: execution",
            "value": 83,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: compilation",
            "value": 198.217,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=3.16 irPasses.noThrowInference=0.0157 irPasses.exceptionRegionPreparation=0.0464 asmjit.compile=8.01 mlir.loweringFromIR=8.41 mlir.pipeline=21.9 llvm.optimizerBuild=0.0064 jit.codegen=88.4 jit.compile=142 other=1.28"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: execution",
            "value": 96,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: compilation",
            "value": 78.803,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds\npasses tracing=3.79 irGeneration=1.42 irPasses.noThrowInference=0.00563 irPasses.exceptionRegionPreparation=0.0256 asmjit.compile=3.38 mlir.loweringFromIR=3.33 mlir.pipeline=9.24 jit.codegen=38.6 jit.compile=55.6 other=0.629"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: execution",
            "value": 70,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: compilation",
            "value": 125.584,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds\npasses tracing=3.68 irGeneration=0.949 irPasses.noThrowInference=0.00788 irPasses.exceptionRegionPreparation=0.0432 asmjit.compile=3.4 mlir.loweringFromIR=5.15 mlir.pipeline=15.7 llvm.optimizerBuild=0.00923 jit.codegen=57.6 jit.compile=92 other=1.13"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: execution",
            "value": 42,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: compilation",
            "value": 47.585,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds\npasses tracing=1.93 irGeneration=0.593 irPasses.exceptionRegionPreparation=0.0212 asmjit.compile=1.73 mlir.loweringFromIR=1.87 mlir.pipeline=5.23 jit.codegen=23.4 jit.compile=34.6 other=0.462"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: execution",
            "value": 43,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: compilation",
            "value": 54.666,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds\npasses tracing=2.66 irGeneration=0.682 irPasses.exceptionRegionPreparation=0.0177 asmjit.compile=2.18 mlir.loweringFromIR=2.13 mlir.pipeline=5.99 jit.codegen=26.7 jit.compile=39.4 other=0.5"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: execution",
            "value": 49,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: compilation",
            "value": 92.266,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds\npasses tracing=6.02 irGeneration=1.35 irPasses.noThrowInference=0.0064 irPasses.exceptionRegionPreparation=0.0296 asmjit.compile=4.07 mlir.loweringFromIR=3.79 mlir.pipeline=11 jit.codegen=43.7 jit.compile=63.9 other=0.695"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: execution",
            "value": 80,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: compilation",
            "value": 67.513,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=3.29 irGeneration=1.06 irPasses.noThrowInference=0.00539 irPasses.exceptionRegionPreparation=0.0259 asmjit.compile=2.95 mlir.loweringFromIR=2.75 mlir.pipeline=8.4 jit.codegen=32.9 jit.compile=47.4 other=0.571"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: execution",
            "value": 60,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: compilation",
            "value": 58.297,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds\npasses tracing=2.89 irGeneration=1.03 irPasses.exceptionRegionPreparation=0.0183 asmjit.compile=2.49 mlir.loweringFromIR=2.42 mlir.pipeline=6.84 jit.codegen=27.8 jit.compile=41.1 other=0.517"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: execution",
            "value": 52,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: compilation",
            "value": 53.326,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds\npasses tracing=2.19 irGeneration=0.744 irPasses.exceptionRegionPreparation=0.0203 asmjit.compile=2.18 mlir.loweringFromIR=2.12 mlir.pipeline=5.96 jit.codegen=25.8 jit.compile=38.6 other=0.489"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: execution",
            "value": 48,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: compilation",
            "value": 52.404,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds\npasses tracing=1.57 irGeneration=0.66 irPasses.exceptionRegionPreparation=0.0187 asmjit.compile=2.12 mlir.loweringFromIR=1.94 mlir.pipeline=5.73 jit.codegen=27 jit.compile=38.7 other=0.525"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: execution",
            "value": 48,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: compilation",
            "value": 16226.786,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds\npasses tracing=1.08e+04 irGeneration=1.75e+03 irPasses.noThrowInference=0.424 irPasses.exceptionRegionPreparation=1.06 asmjit.compile=545 mlir.loweringFromIR=93.5 mlir.pipeline=273 llvm.optimizerBuild=0.00679 jit.codegen=2.24e+03 jit.compile=2.73e+03 other=12.6"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: execution",
            "value": 3042,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: compilation",
            "value": 197.476,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds\npasses tracing=7.65 irGeneration=3.25 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.0818 asmjit.compile=7.17 mlir.loweringFromIR=6.74 mlir.pipeline=19.5 llvm.optimizerBuild=0.00599 jit.codegen=93.5 jit.compile=150 other=1.18"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: execution",
            "value": 89,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: compilation",
            "value": 177.369,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds\npasses tracing=5.83 irGeneration=2.53 irPasses.noThrowInference=0.0111 irPasses.exceptionRegionPreparation=0.0732 asmjit.compile=5.54 mlir.loweringFromIR=5.49 mlir.pipeline=16 llvm.optimizerBuild=0.00607 jit.codegen=88.8 jit.compile=139 other=1.06"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: execution",
            "value": 83,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: compilation",
            "value": 117.171,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds\npasses tracing=4.8 irGeneration=1.61 irPasses.noThrowInference=0.0083 irPasses.exceptionRegionPreparation=0.0243 asmjit.compile=3.47 mlir.loweringFromIR=3.79 mlir.pipeline=10.3 llvm.optimizerBuild=0.00611 jit.codegen=53.4 jit.compile=90.3 other=0.873"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: execution",
            "value": 67,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: compilation",
            "value": 180.076,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds\npasses tracing=3.58 irGeneration=1.18 irPasses.noThrowInference=0.0095 irPasses.exceptionRegionPreparation=0.0488 asmjit.compile=3.89 mlir.loweringFromIR=5.25 mlir.pipeline=17.9 llvm.optimizerBuild=0.0146 jit.codegen=85 jit.compile=143 other=1.46"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: execution",
            "value": 46,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: compilation",
            "value": 1047.277,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=40.5 irGeneration=18.5 irPasses.noThrowInference=0.0626 irPasses.exceptionRegionPreparation=0.616 asmjit.compile=62.4 mlir.loweringFromIR=46.6 mlir.pipeline=222 llvm.optimizerBuild=0.0153 jit.codegen=384 jit.compile=654 other=4.82"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: execution",
            "value": 529,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: compilation",
            "value": 1047.228,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=40.6 irGeneration=18.5 irPasses.noThrowInference=0.0637 irPasses.exceptionRegionPreparation=0.617 asmjit.compile=62.5 mlir.loweringFromIR=46.7 mlir.pipeline=222 llvm.optimizerBuild=0.0162 jit.codegen=381 jit.compile=650 other=4.88"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: execution",
            "value": 527,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: compilation",
            "value": 1037.533,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=40.5 irGeneration=18.7 irPasses.noThrowInference=0.0657 irPasses.exceptionRegionPreparation=0.628 asmjit.compile=63 mlir.loweringFromIR=46.7 mlir.pipeline=217 llvm.optimizerBuild=0.0159 jit.codegen=376 jit.compile=641 other=4.88"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: execution",
            "value": 522,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: compilation",
            "value": 694.793,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds\npasses tracing=28.1 irGeneration=8.73 irPasses.noThrowInference=0.0413 irPasses.exceptionRegionPreparation=0.434 asmjit.compile=27.7 mlir.loweringFromIR=33.2 mlir.pipeline=130 llvm.optimizerBuild=0.0166 jit.codegen=233 jit.compile=460 other=3.37"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: execution",
            "value": 234,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: compilation",
            "value": 678.279,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds\npasses tracing=26.8 irGeneration=8.49 irPasses.noThrowInference=0.0408 irPasses.exceptionRegionPreparation=0.426 asmjit.compile=27.8 mlir.loweringFromIR=31.6 mlir.pipeline=113 llvm.optimizerBuild=0.0148 jit.codegen=245 jit.compile=463 other=3.17"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: execution",
            "value": 207,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: compilation",
            "value": 232.052,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=36.5 irGeneration=8.78 irPasses.noThrowInference=0.0197 irPasses.exceptionRegionPreparation=0.0863 asmjit.compile=19.8 mlir.loweringFromIR=10.6 mlir.pipeline=36.7 llvm.optimizerBuild=0.00523 jit.codegen=78.1 jit.compile=117 other=1.53"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: execution",
            "value": 167,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir suite compilation: total",
            "value": 119588.567,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation: median per pipeline",
            "value": 48.917,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: backend.totalMs",
            "value": 97785.395,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: frontend.totalMs",
            "value": 21143.413,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irGeneration.ms",
            "value": 3487.955,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 48.824,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.35,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.totalMs",
            "value": 60.143,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.codegen.ms",
            "value": 56441.228,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.compile.ms",
            "value": 80293.395,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: llvm.optimizerBuild.ms",
            "value": 2.714,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.loweringFromIR.ms",
            "value": 3262.556,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.pipeline.ms",
            "value": 13752.094,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: tracing.ms",
            "value": 17568.157,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite execution: geometric mean per query",
            "value": 1.54,
            "unit": "ms",
            "extra": "266 queries"
          },
          {
            "name": "mlir suite execution: benchmark_small/ geometric mean",
            "value": 2.538,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "mlir suite execution: bug/ geometric mean",
            "value": 2.646,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "mlir suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "9 queries"
          },
          {
            "name": "mlir suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "19 queries"
          },
          {
            "name": "mlir suite execution: function/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "60 queries"
          },
          {
            "name": "mlir suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "mlir suite execution: inference/ geometric mean",
            "value": 3.6,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "19 queries"
          },
          {
            "name": "mlir suite execution: operator/ geometric mean",
            "value": 1.266,
            "unit": "ms",
            "extra": "81 queries"
          },
          {
            "name": "mlir suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "mlir suite execution: regression/ geometric mean",
            "value": 1.648,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "mlir suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "mlir suite execution: sources/ geometric mean",
            "value": 18.768,
            "unit": "ms",
            "extra": "20 queries"
          },
          {
            "name": "mlir suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "asmjit suite compilation: total",
            "value": 29115.245,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation: median per pipeline",
            "value": 4.081,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: asmjit.compile.ms",
            "value": 8041.032,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: backend.totalMs",
            "value": 8042.473,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: frontend.totalMs",
            "value": 20982.033,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irGeneration.ms",
            "value": 3442.574,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 47.51,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.022,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.totalMs",
            "value": 58.265,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: tracing.ms",
            "value": 17454.227,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite execution: geometric mean per query",
            "value": 2.139,
            "unit": "ms",
            "extra": "173 queries"
          },
          {
            "name": "asmjit suite execution: benchmark_small/ geometric mean",
            "value": 2.768,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "asmjit suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "asmjit suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "asmjit suite execution: formatter/ geometric mean",
            "value": 1.284,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "asmjit suite execution: function/ geometric mean",
            "value": 1.141,
            "unit": "ms",
            "extra": "37 queries"
          },
          {
            "name": "asmjit suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "asmjit suite execution: inference/ geometric mean",
            "value": 3.464,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "asmjit suite execution: operator/ geometric mean",
            "value": 1.757,
            "unit": "ms",
            "extra": "41 queries"
          },
          {
            "name": "asmjit suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: regression/ geometric mean",
            "value": 4.176,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "asmjit suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "asmjit suite execution: sources/ geometric mean",
            "value": 49.243,
            "unit": "ms",
            "extra": "15 queries"
          },
          {
            "name": "asmjit suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "tbc suite compilation: total",
            "value": 22703.173,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation: median per pipeline",
            "value": 3.488,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: backend.totalMs",
            "value": 1571.978,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: frontend.totalMs",
            "value": 21046.775,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irGeneration.ms",
            "value": 3459.644,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 48.115,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.163,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.totalMs",
            "value": 59.018,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: tracing.ms",
            "value": 17501.069,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite execution: geometric mean per query",
            "value": 2.076,
            "unit": "ms",
            "extra": "204 queries"
          },
          {
            "name": "tbc suite execution: benchmark_small/ geometric mean",
            "value": 6.293,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "tbc suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "tbc suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "tbc suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "13 queries"
          },
          {
            "name": "tbc suite execution: function/ geometric mean",
            "value": 1.063,
            "unit": "ms",
            "extra": "34 queries"
          },
          {
            "name": "tbc suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "tbc suite execution: inference/ geometric mean",
            "value": 3.663,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "26 queries"
          },
          {
            "name": "tbc suite execution: operator/ geometric mean",
            "value": 1.509,
            "unit": "ms",
            "extra": "64 queries"
          },
          {
            "name": "tbc suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "tbc suite execution: regression/ geometric mean",
            "value": 2.515,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: sources/ geometric mean",
            "value": 48.827,
            "unit": "ms",
            "extra": "15 queries"
          },
          {
            "name": "tbc suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "cpp suite compilation: total",
            "value": 236428.845,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation: median per pipeline",
            "value": 142.29,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: backend.totalMs",
            "value": 215121.155,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.compile.ms",
            "value": 213726.164,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.loweringFromIR.ms",
            "value": 1392.417,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: frontend.totalMs",
            "value": 21193.247,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irGeneration.ms",
            "value": 3480.255,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 47.579,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.06,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.totalMs",
            "value": 58.797,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: tracing.ms",
            "value": 17626.263,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite execution: geometric mean per query",
            "value": 1.675,
            "unit": "ms",
            "extra": "240 queries"
          },
          {
            "name": "cpp suite execution: benchmark_small/ geometric mean",
            "value": 3.382,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "cpp suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "16 queries"
          },
          {
            "name": "cpp suite execution: function/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "60 queries"
          },
          {
            "name": "cpp suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "cpp suite execution: inference/ geometric mean",
            "value": 4.12,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "12 queries"
          },
          {
            "name": "cpp suite execution: operator/ geometric mean",
            "value": 1.309,
            "unit": "ms",
            "extra": "79 queries"
          },
          {
            "name": "cpp suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: regression/ geometric mean",
            "value": 1.555,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "cpp suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "cpp suite execution: sources/ geometric mean",
            "value": 38.41,
            "unit": "ms",
            "extra": "16 queries"
          },
          {
            "name": "cpp suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "name": "Philipp Grulich",
            "username": "PhilippGrulich",
            "email": "philippgrulich@hotmail.de"
          },
          "committer": {
            "name": "GitHub",
            "username": "web-flow",
            "email": "noreply@github.com"
          },
          "id": "fbab708e92efc884974f2231e80dea41dc38084b",
          "message": "Fix the NebulaStream job: fmt include, ambiguous memcmp, untimed benchmark queries (#563)",
          "timestamp": "2026-12-11T16:29:00Z",
          "url": "https://github.com/nebulastream/nautilus/commit/fbab708e92efc884974f2231e80dea41dc38084b"
        },
        "date": 1797478230135,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "mlir query nexmark scan: compilation",
            "value": 71.67,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.14 irGeneration=1.27 irPasses.noThrowInference=0.00519 irPasses.exceptionRegionPreparation=0.0251 mlir.loweringFromIR=2.91 mlir.pipeline=8.89 jit.codegen=37.4 jit.compile=54 other=0.723"
          },
          {
            "name": "mlir query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q1 map: compilation",
            "value": 41.815,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.85 irGeneration=0.455 irPasses.exceptionRegionPreparation=0.0195 mlir.loweringFromIR=1.83 mlir.pipeline=5.48 jit.codegen=20.2 jit.compile=30.7 other=0.573"
          },
          {
            "name": "mlir query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q2 filter: compilation",
            "value": 74.654,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.94 irGeneration=1.45 irPasses.noThrowInference=0.00577 irPasses.exceptionRegionPreparation=0.0241 mlir.loweringFromIR=3.09 mlir.pipeline=9.47 jit.codegen=38.2 jit.compile=55.2 other=0.723"
          },
          {
            "name": "mlir query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 672.397,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=27.4 irGeneration=13.2 irPasses.noThrowInference=0.0548 irPasses.exceptionRegionPreparation=0.462 mlir.loweringFromIR=24.4 mlir.pipeline=109 llvm.optimizerBuild=0.0282 jit.codegen=283 jit.compile=478 other=6.06"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: compilation",
            "value": 1183.771,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=78.8 irGeneration=45.9 irPasses.noThrowInference=0.195 irPasses.exceptionRegionPreparation=0.987 mlir.loweringFromIR=53.6 mlir.pipeline=244 llvm.optimizerBuild=0.0179 jit.codegen=465 jit.compile=749 other=10.5"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1087.828,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=68.2 irGeneration=41 irPasses.noThrowInference=0.179 irPasses.exceptionRegionPreparation=0.958 mlir.loweringFromIR=48.2 mlir.pipeline=216 llvm.optimizerBuild=0.0189 jit.codegen=433 jit.compile=699 other=9.61"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb filter group sum: compilation",
            "value": 130.867,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.17 irGeneration=1.53 irPasses.noThrowInference=0.00969 irPasses.exceptionRegionPreparation=0.0286 mlir.loweringFromIR=3.93 mlir.pipeline=13.3 llvm.optimizerBuild=0.00686 jit.codegen=60.5 jit.compile=101 other=1.26"
          },
          {
            "name": "mlir query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb varsized filter group count: compilation",
            "value": 130.244,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.31 irGeneration=2.1 irPasses.noThrowInference=0.00966 irPasses.exceptionRegionPreparation=0.0288 mlir.loweringFromIR=3.69 mlir.pipeline=12.8 llvm.optimizerBuild=0.00598 jit.codegen=59.9 jit.compile=101 other=1.21"
          },
          {
            "name": "mlir query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group avg: compilation",
            "value": 166.829,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=2.89 irPasses.noThrowInference=0.0134 irPasses.exceptionRegionPreparation=0.0415 mlir.loweringFromIR=5.6 mlir.pipeline=18.3 llvm.optimizerBuild=0.00758 jit.codegen=72.7 jit.compile=126 other=1.42"
          },
          {
            "name": "mlir query lrb sliding group avg: execution",
            "value": 37,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group count: compilation",
            "value": 165.614,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.1 irGeneration=2.27 irPasses.noThrowInference=0.0118 irPasses.exceptionRegionPreparation=0.0363 mlir.loweringFromIR=4.71 mlir.pipeline=15.6 llvm.optimizerBuild=0.00595 jit.codegen=73.8 jit.compile=129 other=1.33"
          },
          {
            "name": "mlir query lrb sliding group count: execution",
            "value": 26,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: compilation",
            "value": 134.502,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.48 irGeneration=1.58 irPasses.noThrowInference=0.01 irPasses.exceptionRegionPreparation=0.0294 mlir.loweringFromIR=3.97 mlir.pipeline=13.6 llvm.optimizerBuild=0.00711 jit.codegen=62.9 jit.compile=104 other=1.29"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: compilation",
            "value": 187.433,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=3 irPasses.noThrowInference=0.0158 irPasses.exceptionRegionPreparation=0.0492 mlir.loweringFromIR=6.64 mlir.pipeline=22.2 llvm.optimizerBuild=0.00729 jit.codegen=88.4 jit.compile=141 other=1.54"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs range filter: compilation",
            "value": 73.969,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.81 irGeneration=1.44 irPasses.noThrowInference=0.00579 irPasses.exceptionRegionPreparation=0.0262 mlir.loweringFromIR=2.99 mlir.pipeline=9.27 jit.codegen=38.1 jit.compile=54.9 other=0.722"
          },
          {
            "name": "mlir query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs union: compilation",
            "value": 94.26,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.38 irGeneration=0.834 irPasses.noThrowInference=0.00797 irPasses.exceptionRegionPreparation=0.0391 mlir.loweringFromIR=3.17 mlir.pipeline=11.5 llvm.optimizerBuild=0.00893 jit.codegen=45.3 jit.compile=71.8 other=1.5"
          },
          {
            "name": "mlir query debs union: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query wide arithmetic expression: compilation",
            "value": 46.518,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.94 irGeneration=0.603 irPasses.exceptionRegionPreparation=0.0212 mlir.loweringFromIR=1.87 mlir.pipeline=5.27 jit.codegen=23.9 jit.compile=35.4 other=0.565"
          },
          {
            "name": "mlir query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested maps: compilation",
            "value": 52.628,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.56 irGeneration=0.698 irPasses.exceptionRegionPreparation=0.0178 mlir.loweringFromIR=2.15 mlir.pipeline=6.02 jit.codegen=26.9 jit.compile=39.7 other=0.603"
          },
          {
            "name": "mlir query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query round all integer widths: compilation",
            "value": 88.548,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.03 irGeneration=1.41 irPasses.noThrowInference=0.00661 irPasses.exceptionRegionPreparation=0.0321 mlir.loweringFromIR=3.7 mlir.pipeline=11.1 jit.codegen=44.1 jit.compile=64.6 other=0.756"
          },
          {
            "name": "mlir query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query string concat: compilation",
            "value": 65.363,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.34 irGeneration=1.09 irPasses.noThrowInference=0.00535 irPasses.exceptionRegionPreparation=0.0265 mlir.loweringFromIR=2.75 mlir.pipeline=8.42 jit.codegen=33.5 jit.compile=48.4 other=0.681"
          },
          {
            "name": "mlir query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query filter on string concat: compilation",
            "value": 55.902,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.79 irGeneration=1.04 irPasses.exceptionRegionPreparation=0.0186 mlir.loweringFromIR=2.41 mlir.pipeline=6.88 jit.codegen=27.9 jit.compile=41.3 other=0.63"
          },
          {
            "name": "mlir query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query varsized in list filter: compilation",
            "value": 51.767,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.22 irGeneration=0.745 irPasses.exceptionRegionPreparation=0.0197 mlir.loweringFromIR=2.12 mlir.pipeline=5.95 jit.codegen=26.1 jit.compile=39.1 other=0.614"
          },
          {
            "name": "mlir query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested json scan: compilation",
            "value": 50.547,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.63 irGeneration=0.655 irPasses.exceptionRegionPreparation=0.0189 mlir.loweringFromIR=1.93 mlir.pipeline=5.66 jit.codegen=27.6 jit.compile=39.3 other=0.583"
          },
          {
            "name": "mlir query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query widest schema scan: compilation",
            "value": 16234.039,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.09e+04 irGeneration=1.82e+03 irPasses.noThrowInference=0.522 irPasses.exceptionRegionPreparation=1.3 mlir.loweringFromIR=83.5 mlir.pipeline=342 llvm.optimizerBuild=0.00617 jit.codegen=2.54e+03 jit.compile=3.09e+03 other=21.7"
          },
          {
            "name": "mlir query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "mlir query tumbling all aggregates: compilation",
            "value": 189.335,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.05 irGeneration=3.08 irPasses.noThrowInference=0.0146 irPasses.exceptionRegionPreparation=0.0843 mlir.loweringFromIR=6.01 mlir.pipeline=19.7 llvm.optimizerBuild=0.0081 jit.codegen=93.7 jit.compile=149 other=1.47"
          },
          {
            "name": "mlir query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling median of expression: compilation",
            "value": 170.403,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.12 irGeneration=2.36 irPasses.noThrowInference=0.0123 irPasses.exceptionRegionPreparation=0.0769 mlir.loweringFromIR=4.74 mlir.pipeline=16.2 llvm.optimizerBuild=0.00734 jit.codegen=88.5 jit.compile=139 other=1.33"
          },
          {
            "name": "mlir query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding group count: compilation",
            "value": 113.502,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=4.97 irGeneration=1.41 irPasses.noThrowInference=0.00845 irPasses.exceptionRegionPreparation=0.0256 mlir.loweringFromIR=3.23 mlir.pipeline=10.6 llvm.optimizerBuild=0.00617 jit.codegen=54.3 jit.compile=90.6 other=1.18"
          },
          {
            "name": "mlir query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query aggregation of union: compilation",
            "value": 124.396,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.78 irGeneration=0.978 irPasses.noThrowInference=0.00903 irPasses.exceptionRegionPreparation=0.0414 mlir.loweringFromIR=3.3 mlir.pipeline=12.2 llvm.optimizerBuild=0.0126 jit.codegen=60.9 jit.compile=101 other=1.98"
          },
          {
            "name": "mlir query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling left outer join: compilation",
            "value": 901.009,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.7 irGeneration=20.1 irPasses.noThrowInference=0.11 irPasses.exceptionRegionPreparation=0.668 mlir.loweringFromIR=35.1 mlir.pipeline=147 llvm.optimizerBuild=0.0155 jit.codegen=403 jit.compile=654 other=6.06"
          },
          {
            "name": "mlir query tumbling left outer join: execution",
            "value": 12,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling full outer join: compilation",
            "value": 868.88,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37 irGeneration=19.8 irPasses.noThrowInference=0.0984 irPasses.exceptionRegionPreparation=0.641 mlir.loweringFromIR=34.2 mlir.pipeline=146 llvm.optimizerBuild=0.0141 jit.codegen=387 jit.compile=626 other=5.88"
          },
          {
            "name": "mlir query tumbling full outer join: execution",
            "value": 14,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding right outer join: compilation",
            "value": 871.361,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.5 irGeneration=19.6 irPasses.noThrowInference=0.0864 irPasses.exceptionRegionPreparation=0.623 mlir.loweringFromIR=33.6 mlir.pipeline=145 llvm.optimizerBuild=0.014 jit.codegen=386 jit.compile=629 other=5.55"
          },
          {
            "name": "mlir query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding inner join: compilation",
            "value": 540.238,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=24.1 irGeneration=8.87 irPasses.noThrowInference=0.0394 irPasses.exceptionRegionPreparation=0.419 mlir.loweringFromIR=22.7 mlir.pipeline=93.6 llvm.optimizerBuild=0.0157 jit.codegen=221 jit.compile=387 other=3.77"
          },
          {
            "name": "mlir query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested join quoted identifiers: compilation",
            "value": 520.27,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=22.8 irGeneration=8.43 irPasses.noThrowInference=0.0393 irPasses.exceptionRegionPreparation=0.419 mlir.loweringFromIR=20.5 mlir.pipeline=86.9 llvm.optimizerBuild=0.0139 jit.codegen=214 jit.compile=375 other=3.75"
          },
          {
            "name": "mlir query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query medical cast filter: compilation",
            "value": 216.913,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=37.2 irGeneration=9.99 irPasses.noThrowInference=0.0265 irPasses.exceptionRegionPreparation=0.091 mlir.loweringFromIR=9.3 mlir.pipeline=37.3 jit.codegen=80.9 jit.compile=120 other=1.96"
          },
          {
            "name": "mlir query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark scan: compilation",
            "value": 7.964,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.16 irGeneration=1.28 irPasses.noThrowInference=0.00545 irPasses.exceptionRegionPreparation=0.0235 asmjit.compile=3.31 backend=0.0502 other=0.136"
          },
          {
            "name": "asmjit query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q1 map: compilation",
            "value": 4.116,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.69 irGeneration=0.479 irPasses.exceptionRegionPreparation=0.0181 asmjit.compile=1.72 backend=0.0473 other=0.107"
          },
          {
            "name": "asmjit query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q2 filter: compilation",
            "value": 9.012,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.92 irGeneration=1.42 irPasses.noThrowInference=0.00575 irPasses.exceptionRegionPreparation=0.0243 asmjit.compile=3.49 backend=0.0487 other=0.143"
          },
          {
            "name": "asmjit query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: compilation",
            "value": 71.508,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=26.3 irGeneration=12.5 irPasses.noThrowInference=0.0473 irPasses.exceptionRegionPreparation=0.445 asmjit.compile=31.7 backend=0.0736 other=0.729"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: compilation",
            "value": 283.318,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=79.6 irGeneration=46.2 irPasses.noThrowInference=0.191 irPasses.exceptionRegionPreparation=0.977 asmjit.compile=153 backend=0.0826 other=2.16"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: compilation",
            "value": 238.947,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=69.3 irGeneration=40.1 irPasses.noThrowInference=0.178 irPasses.exceptionRegionPreparation=0.992 asmjit.compile=126 backend=0.085 other=2.03"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb filter group sum: compilation",
            "value": 14.356,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=7.89 irGeneration=1.8 irPasses.noThrowInference=0.00962 irPasses.exceptionRegionPreparation=0.0299 asmjit.compile=4.33 backend=0.0434 other=0.175"
          },
          {
            "name": "asmjit query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb varsized filter group count: compilation",
            "value": 15.157,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.16 irGeneration=2.37 irPasses.noThrowInference=0.00931 irPasses.exceptionRegionPreparation=0.0283 asmjit.compile=4.25 backend=0.0447 other=0.214"
          },
          {
            "name": "asmjit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group avg: compilation",
            "value": 21.19,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.2 irGeneration=3.12 irPasses.noThrowInference=0.0131 irPasses.exceptionRegionPreparation=0.0412 asmjit.compile=6.6 backend=0.0529 other=0.232"
          },
          {
            "name": "asmjit query lrb sliding group avg: execution",
            "value": 52,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group count: compilation",
            "value": 18.887,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11 irGeneration=2.45 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0358 asmjit.compile=5.11 backend=0.0427 other=0.193"
          },
          {
            "name": "asmjit query lrb sliding group count: execution",
            "value": 33,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: compilation",
            "value": 15.079,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.29 irGeneration=1.79 irPasses.noThrowInference=0.0101 irPasses.exceptionRegionPreparation=0.0286 asmjit.compile=4.73 backend=0.0444 other=0.192"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: compilation",
            "value": 23.352,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=3.29 irPasses.noThrowInference=0.0163 irPasses.exceptionRegionPreparation=0.0493 asmjit.compile=8.2 backend=0.047 other=0.249"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs range filter: compilation",
            "value": 8.911,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.81 irGeneration=1.43 irPasses.noThrowInference=0.00586 irPasses.exceptionRegionPreparation=0.0267 asmjit.compile=3.45 backend=0.0477 other=0.15"
          },
          {
            "name": "asmjit query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs union: compilation",
            "value": 7.373,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.15 irGeneration=0.85 irPasses.noThrowInference=0.00733 irPasses.exceptionRegionPreparation=0.0368 asmjit.compile=3.05 backend=0.0471 other=0.184"
          },
          {
            "name": "asmjit query debs union: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query wide arithmetic expression: compilation",
            "value": 4.46,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.96 irGeneration=0.596 irPasses.exceptionRegionPreparation=0.0208 asmjit.compile=1.73 backend=0.0435 other=0.113"
          },
          {
            "name": "asmjit query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested maps: compilation",
            "value": 5.621,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.54 irGeneration=0.693 irPasses.exceptionRegionPreparation=0.0176 asmjit.compile=2.22 backend=0.043 other=0.116"
          },
          {
            "name": "asmjit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query round all integer widths: compilation",
            "value": 11.847,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.16 irGeneration=1.37 irPasses.noThrowInference=0.00648 irPasses.exceptionRegionPreparation=0.0296 asmjit.compile=4.11 backend=0.0474 other=0.145"
          },
          {
            "name": "asmjit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query string concat: compilation",
            "value": 7.63,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.35 irGeneration=1.08 irPasses.noThrowInference=0.0053 irPasses.exceptionRegionPreparation=0.027 asmjit.compile=2.96 backend=0.0412 other=0.138"
          },
          {
            "name": "asmjit query filter on string concat: compilation",
            "value": 6.659,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.9 irGeneration=1.05 irPasses.exceptionRegionPreparation=0.0187 asmjit.compile=2.49 backend=0.0427 other=0.127"
          },
          {
            "name": "asmjit query varsized in list filter: compilation",
            "value": 5.293,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.18 irGeneration=0.744 irPasses.exceptionRegionPreparation=0.0198 asmjit.compile=2.17 backend=0.0422 other=0.115"
          },
          {
            "name": "asmjit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested json scan: compilation",
            "value": 4.513,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.57 irGeneration=0.652 irPasses.exceptionRegionPreparation=0.0188 asmjit.compile=2.12 backend=0.042 other=0.113"
          },
          {
            "name": "asmjit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query widest schema scan: compilation",
            "value": 13995.201,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.1e+04 irGeneration=2.44e+03 irPasses.noThrowInference=0.481 irPasses.exceptionRegionPreparation=1.02 asmjit.compile=554 backend=0.0773 other=4.44"
          },
          {
            "name": "asmjit query widest schema scan: execution",
            "value": 33,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "asmjit query tumbling all aggregates: compilation",
            "value": 18.69,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.69 irGeneration=3.32 irPasses.noThrowInference=0.0146 irPasses.exceptionRegionPreparation=0.0867 asmjit.compile=7.31 backend=0.0549 other=0.238"
          },
          {
            "name": "asmjit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling median of expression: compilation",
            "value": 14.284,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=5.82 irGeneration=2.5 irPasses.noThrowInference=0.0111 irPasses.exceptionRegionPreparation=0.0741 asmjit.compile=5.58 backend=0.0542 other=0.224"
          },
          {
            "name": "asmjit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding group count: compilation",
            "value": 10.314,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=4.83 irGeneration=1.64 irPasses.noThrowInference=0.00847 irPasses.exceptionRegionPreparation=0.0255 asmjit.compile=3.55 backend=0.0495 other=0.19"
          },
          {
            "name": "asmjit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query aggregation of union: compilation",
            "value": 7.164,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.67 irGeneration=0.991 irPasses.noThrowInference=0.0084 irPasses.exceptionRegionPreparation=0.0375 asmjit.compile=3.11 backend=0.0485 other=0.216"
          },
          {
            "name": "asmjit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling left outer join: compilation",
            "value": 128.941,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.3 irGeneration=19.8 irPasses.noThrowInference=0.0963 irPasses.exceptionRegionPreparation=0.637 asmjit.compile=70.2 backend=0.08 other=1.29"
          },
          {
            "name": "asmjit query tumbling left outer join: execution",
            "value": 15,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling full outer join: compilation",
            "value": 126.458,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.1 irGeneration=19.5 irPasses.noThrowInference=0.0952 irPasses.exceptionRegionPreparation=0.624 asmjit.compile=69.1 backend=0.0736 other=1.23"
          },
          {
            "name": "asmjit query tumbling full outer join: execution",
            "value": 18,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding right outer join: compilation",
            "value": 124.909,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.1 irGeneration=19 irPasses.noThrowInference=0.0778 irPasses.exceptionRegionPreparation=0.631 asmjit.compile=67.9 backend=0.0845 other=1.1"
          },
          {
            "name": "asmjit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding inner join: compilation",
            "value": 58.589,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=23.8 irGeneration=8.71 irPasses.noThrowInference=0.0421 irPasses.exceptionRegionPreparation=0.424 asmjit.compile=25.2 backend=0.0679 other=0.618"
          },
          {
            "name": "asmjit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested join quoted identifiers: compilation",
            "value": 58.233,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=22.2 irGeneration=8.5 irPasses.noThrowInference=0.0376 irPasses.exceptionRegionPreparation=0.413 asmjit.compile=26 backend=0.0647 other=0.597"
          },
          {
            "name": "asmjit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query medical cast filter: compilation",
            "value": 68.752,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.9 irGeneration=9.32 irPasses.noThrowInference=0.0274 irPasses.exceptionRegionPreparation=0.0938 asmjit.compile=21.8 backend=0.0687 other=0.4"
          },
          {
            "name": "asmjit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark scan: compilation",
            "value": 5.589,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.31 irGeneration=1.28 irPasses.noThrowInference=0.00539 irPasses.exceptionRegionPreparation=0.0231 backend=0.834 other=0.142"
          },
          {
            "name": "bc query nexmark scan: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q1 map: compilation",
            "value": 2.809,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.77 irGeneration=0.462 irPasses.exceptionRegionPreparation=0.0179 backend=0.447 other=0.111"
          },
          {
            "name": "bc query nexmark q1 map: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: compilation",
            "value": 51.925,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=29.4 irGeneration=13.8 irPasses.noThrowInference=0.0504 irPasses.exceptionRegionPreparation=0.461 backend=7.25 other=0.776"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: execution",
            "value": 35,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join: compilation",
            "value": 144.94,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=80.1 irGeneration=45.8 irPasses.noThrowInference=0.183 irPasses.exceptionRegionPreparation=0.993 backend=16 other=1.91"
          },
          {
            "name": "bc query nexmark q8 tumbling join: execution",
            "value": 33,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: compilation",
            "value": 124.567,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=68.6 irGeneration=39.1 irPasses.noThrowInference=0.148 irPasses.exceptionRegionPreparation=0.885 backend=14.4 other=1.66"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: execution",
            "value": 9,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query lrb sliding group count: compilation",
            "value": 16.056,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=2.58 irPasses.noThrowInference=0.0118 irPasses.exceptionRegionPreparation=0.0357 backend=1.86 other=0.208"
          },
          {
            "name": "bc query lrb sliding group count: execution",
            "value": 231,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: compilation",
            "value": 18.028,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.9 irGeneration=3.23 irPasses.noThrowInference=0.016 irPasses.exceptionRegionPreparation=0.047 backend=2.46 other=0.218"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query debs union: compilation",
            "value": 5.461,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.34 irGeneration=0.977 irPasses.noThrowInference=0.00743 irPasses.exceptionRegionPreparation=0.0378 backend=0.909 other=0.174"
          },
          {
            "name": "bc query debs union: execution",
            "value": 17,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query wide arithmetic expression: compilation",
            "value": 3.159,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.95 irGeneration=0.604 irPasses.exceptionRegionPreparation=0.0209 backend=0.476 other=0.108"
          },
          {
            "name": "bc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested maps: compilation",
            "value": 3.969,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.57 irGeneration=0.695 irPasses.exceptionRegionPreparation=0.0177 backend=0.575 other=0.117"
          },
          {
            "name": "bc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query round all integer widths: compilation",
            "value": 8.646,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.09 irGeneration=1.37 irPasses.noThrowInference=0.00638 irPasses.exceptionRegionPreparation=0.0303 backend=1.02 other=0.141"
          },
          {
            "name": "bc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query string concat: compilation",
            "value": 5.373,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.33 irGeneration=1.1 irPasses.noThrowInference=0.00534 irPasses.exceptionRegionPreparation=0.0267 backend=0.75 other=0.134"
          },
          {
            "name": "bc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested json scan: compilation",
            "value": 2.917,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.61 irGeneration=0.666 irPasses.exceptionRegionPreparation=0.0188 backend=0.513 other=0.117"
          },
          {
            "name": "bc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding group count: compilation",
            "value": 8.205,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.06 irGeneration=1.69 irPasses.noThrowInference=0.00844 irPasses.exceptionRegionPreparation=0.0251 backend=1.2 other=0.167"
          },
          {
            "name": "bc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query aggregation of union: compilation",
            "value": 5.315,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.89 irGeneration=1.17 irPasses.noThrowInference=0.00849 irPasses.exceptionRegionPreparation=0.0414 backend=0.956 other=0.193"
          },
          {
            "name": "bc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling left outer join: compilation",
            "value": 70.615,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38 irGeneration=21.2 irPasses.noThrowInference=0.0984 irPasses.exceptionRegionPreparation=0.644 backend=9.82 other=1.22"
          },
          {
            "name": "bc query tumbling left outer join: execution",
            "value": 87,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling full outer join: compilation",
            "value": 70.856,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.9 irGeneration=21.2 irPasses.noThrowInference=0.0837 irPasses.exceptionRegionPreparation=0.644 backend=9.79 other=1.09"
          },
          {
            "name": "bc query tumbling full outer join: execution",
            "value": 99,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding right outer join: compilation",
            "value": 70.151,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.8 irGeneration=20.6 irPasses.noThrowInference=0.0979 irPasses.exceptionRegionPreparation=0.641 backend=9.75 other=1.17"
          },
          {
            "name": "bc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding inner join: compilation",
            "value": 43.141,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=25.6 irGeneration=9.97 irPasses.noThrowInference=0.0427 irPasses.exceptionRegionPreparation=0.438 backend=6.58 other=0.587"
          },
          {
            "name": "bc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested join quoted identifiers: compilation",
            "value": 40.133,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=24 irGeneration=9.02 irPasses.noThrowInference=0.0415 irPasses.exceptionRegionPreparation=0.416 backend=6.2 other=0.574"
          },
          {
            "name": "bc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark scan: compilation",
            "value": 5.651,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.19 irGeneration=1.27 irPasses.noThrowInference=0.00538 irPasses.exceptionRegionPreparation=0.0235 backend=0.995 other=0.138"
          },
          {
            "name": "tbc query nexmark scan: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q1 map: compilation",
            "value": 2.877,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.74 irGeneration=0.474 irPasses.exceptionRegionPreparation=0.0179 backend=0.542 other=0.11"
          },
          {
            "name": "tbc query nexmark q1 map: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q2 filter: compilation",
            "value": 6.588,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=4.01 irGeneration=1.44 irPasses.noThrowInference=0.00577 irPasses.exceptionRegionPreparation=0.0242 backend=1.04 other=0.142"
          },
          {
            "name": "tbc query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: compilation",
            "value": 51.965,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=28.6 irGeneration=13.5 irPasses.noThrowInference=0.0489 irPasses.exceptionRegionPreparation=0.46 backend=8.68 other=0.717"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: compilation",
            "value": 150.938,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=81.5 irGeneration=47.4 irPasses.noThrowInference=0.174 irPasses.exceptionRegionPreparation=0.954 backend=19.1 other=1.85"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: execution",
            "value": 25,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: compilation",
            "value": 132.549,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=69.2 irGeneration=41.8 irPasses.noThrowInference=0.172 irPasses.exceptionRegionPreparation=0.979 backend=17.9 other=1.9"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb filter group sum: compilation",
            "value": 11.966,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.18 irGeneration=1.81 irPasses.noThrowInference=0.00963 irPasses.exceptionRegionPreparation=0.0284 backend=1.73 other=0.174"
          },
          {
            "name": "tbc query ysb filter group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb varsized filter group count: compilation",
            "value": 12.735,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.48 irGeneration=2.39 irPasses.noThrowInference=0.00958 irPasses.exceptionRegionPreparation=0.0288 backend=1.67 other=0.18"
          },
          {
            "name": "tbc query ysb varsized filter group count: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group avg: compilation",
            "value": 17.379,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=3.18 irPasses.noThrowInference=0.0137 irPasses.exceptionRegionPreparation=0.0425 backend=2.5 other=0.213"
          },
          {
            "name": "tbc query lrb sliding group avg: execution",
            "value": 263,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group count: compilation",
            "value": 16.381,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.4 irGeneration=2.52 irPasses.noThrowInference=0.0119 irPasses.exceptionRegionPreparation=0.0354 backend=2.23 other=0.187"
          },
          {
            "name": "tbc query lrb sliding group count: execution",
            "value": 144,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: compilation",
            "value": 12.512,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.67 irGeneration=1.87 irPasses.noThrowInference=0.00983 irPasses.exceptionRegionPreparation=0.0289 backend=1.79 other=0.191"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: compilation",
            "value": 18.286,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.8 irGeneration=3.21 irPasses.noThrowInference=0.0156 irPasses.exceptionRegionPreparation=0.049 backend=3 other=0.206"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs range filter: compilation",
            "value": 6.517,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.9 irGeneration=1.42 irPasses.noThrowInference=0.00606 irPasses.exceptionRegionPreparation=0.0265 backend=1.03 other=0.138"
          },
          {
            "name": "tbc query debs range filter: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs union: compilation",
            "value": 5.717,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.38 irGeneration=0.957 irPasses.noThrowInference=0.00722 irPasses.exceptionRegionPreparation=0.0363 backend=1.09 other=0.173"
          },
          {
            "name": "tbc query debs union: execution",
            "value": 12,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query wide arithmetic expression: compilation",
            "value": 3.195,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.92 irGeneration=0.585 irPasses.exceptionRegionPreparation=0.0211 backend=0.569 other=0.111"
          },
          {
            "name": "tbc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested maps: compilation",
            "value": 4.06,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.55 irGeneration=0.687 irPasses.exceptionRegionPreparation=0.0177 backend=0.676 other=0.118"
          },
          {
            "name": "tbc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query round all integer widths: compilation",
            "value": 8.971,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.15 irGeneration=1.36 irPasses.noThrowInference=0.00673 irPasses.exceptionRegionPreparation=0.0298 backend=1.18 other=0.141"
          },
          {
            "name": "tbc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query string concat: compilation",
            "value": 5.581,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.37 irGeneration=1.09 irPasses.noThrowInference=0.00527 irPasses.exceptionRegionPreparation=0.0266 backend=0.893 other=0.136"
          },
          {
            "name": "tbc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query filter on string concat: compilation",
            "value": 4.781,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.8 irGeneration=1.03 irPasses.exceptionRegionPreparation=0.0184 backend=0.792 other=0.124"
          },
          {
            "name": "tbc query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query varsized in list filter: compilation",
            "value": 3.699,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.14 irGeneration=0.733 irPasses.exceptionRegionPreparation=0.0197 backend=0.659 other=0.112"
          },
          {
            "name": "tbc query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested json scan: compilation",
            "value": 3.135,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.71 irGeneration=0.671 irPasses.exceptionRegionPreparation=0.0188 backend=0.602 other=0.112"
          },
          {
            "name": "tbc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query widest schema scan: compilation",
            "value": 13232.209,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.1e+04 irGeneration=2.17e+03 irPasses.noThrowInference=0.471 irPasses.exceptionRegionPreparation=0.975 backend=42.2 other=4.19"
          },
          {
            "name": "tbc query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc query tumbling all aggregates: compilation",
            "value": 14.15,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.04 irGeneration=3.34 irPasses.noThrowInference=0.0141 irPasses.exceptionRegionPreparation=0.0892 backend=2.4 other=0.234"
          },
          {
            "name": "tbc query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling median of expression: compilation",
            "value": 10.766,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.1 irGeneration=2.58 irPasses.noThrowInference=0.0112 irPasses.exceptionRegionPreparation=0.0741 backend=1.8 other=0.214"
          },
          {
            "name": "tbc query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding group count: compilation",
            "value": 8.504,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.14 irGeneration=1.65 irPasses.noThrowInference=0.00869 irPasses.exceptionRegionPreparation=0.0252 backend=1.47 other=0.174"
          },
          {
            "name": "tbc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query aggregation of union: compilation",
            "value": 5.47,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.89 irGeneration=1.18 irPasses.noThrowInference=0.00857 irPasses.exceptionRegionPreparation=0.038 backend=1.13 other=0.194"
          },
          {
            "name": "tbc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling left outer join: compilation",
            "value": 72.884,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38 irGeneration=21.2 irPasses.noThrowInference=0.0947 irPasses.exceptionRegionPreparation=0.653 backend=11.6 other=1.15"
          },
          {
            "name": "tbc query tumbling left outer join: execution",
            "value": 63,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling full outer join: compilation",
            "value": 72.557,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.7 irGeneration=21.2 irPasses.noThrowInference=0.108 irPasses.exceptionRegionPreparation=0.652 backend=11.7 other=1.21"
          },
          {
            "name": "tbc query tumbling full outer join: execution",
            "value": 73,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding right outer join: compilation",
            "value": 72.212,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.8 irGeneration=20.9 irPasses.noThrowInference=0.0918 irPasses.exceptionRegionPreparation=0.646 backend=11.6 other=1.15"
          },
          {
            "name": "tbc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding inner join: compilation",
            "value": 45.425,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=26.4 irGeneration=10.2 irPasses.noThrowInference=0.0412 irPasses.exceptionRegionPreparation=0.429 backend=7.77 other=0.549"
          },
          {
            "name": "tbc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested join quoted identifiers: compilation",
            "value": 41.532,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=24.1 irGeneration=9.12 irPasses.noThrowInference=0.0385 irPasses.exceptionRegionPreparation=0.423 backend=7.24 other=0.594"
          },
          {
            "name": "tbc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query medical cast filter: compilation",
            "value": 51.269,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=37.1 irGeneration=9.71 irPasses.noThrowInference=0.0269 irPasses.exceptionRegionPreparation=0.0906 backend=4.21 other=0.447"
          },
          {
            "name": "tbc query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark scan: compilation",
            "value": 6.054,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.2 irGeneration=1.26 irPasses.noThrowInference=0.00561 irPasses.exceptionRegionPreparation=0.0233 backend=1.37 other=0.134"
          },
          {
            "name": "tbc-jit query nexmark scan: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q1 map: compilation",
            "value": 3.293,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.76 irGeneration=0.495 irPasses.exceptionRegionPreparation=0.0179 backend=0.892 other=0.108"
          },
          {
            "name": "tbc-jit query nexmark q1 map: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: compilation",
            "value": 6.849,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.87 irGeneration=1.42 irPasses.noThrowInference=0.00579 irPasses.exceptionRegionPreparation=0.0242 backend=1.4 other=0.142"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: compilation",
            "value": 53.483,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=28.7 irGeneration=13.7 irPasses.noThrowInference=0.0487 irPasses.exceptionRegionPreparation=0.46 backend=9.78 other=0.72"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: execution",
            "value": 19,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: compilation",
            "value": 149.927,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=80 irGeneration=46.3 irPasses.noThrowInference=0.179 irPasses.exceptionRegionPreparation=0.964 backend=20.6 other=1.88"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: execution",
            "value": 20,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: compilation",
            "value": 129.953,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=69.4 irGeneration=39.1 irPasses.noThrowInference=0.157 irPasses.exceptionRegionPreparation=0.906 backend=19 other=1.73"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb filter group sum: compilation",
            "value": 12.562,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.31 irGeneration=1.85 irPasses.noThrowInference=0.0101 irPasses.exceptionRegionPreparation=0.0279 backend=2.21 other=0.179"
          },
          {
            "name": "tbc-jit query ysb filter group sum: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: compilation",
            "value": 13.233,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.46 irGeneration=2.41 irPasses.noThrowInference=0.00994 irPasses.exceptionRegionPreparation=0.0278 backend=2.11 other=0.183"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: compilation",
            "value": 17.964,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=3.09 irPasses.noThrowInference=0.0129 irPasses.exceptionRegionPreparation=0.0419 backend=2.99 other=0.195"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: execution",
            "value": 160,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group count: compilation",
            "value": 17.575,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=2.61 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0368 backend=2.78 other=0.183"
          },
          {
            "name": "tbc-jit query lrb sliding group count: execution",
            "value": 103,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: compilation",
            "value": 13,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.7 irGeneration=1.82 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.0288 backend=2.25 other=0.188"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: compilation",
            "value": 18.859,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.8 irGeneration=3.22 irPasses.noThrowInference=0.0155 irPasses.exceptionRegionPreparation=0.0478 backend=3.6 other=0.21"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs range filter: compilation",
            "value": 6.951,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.92 irGeneration=1.44 irPasses.noThrowInference=0.00561 irPasses.exceptionRegionPreparation=0.0265 backend=1.42 other=0.141"
          },
          {
            "name": "tbc-jit query debs range filter: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs union: compilation",
            "value": 6.04,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.33 irGeneration=0.982 irPasses.noThrowInference=0.00746 irPasses.exceptionRegionPreparation=0.0375 backend=1.49 other=0.169"
          },
          {
            "name": "tbc-jit query debs union: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: compilation",
            "value": 3.595,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.94 irGeneration=0.598 irPasses.exceptionRegionPreparation=0.0214 backend=0.902 other=0.11"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested maps: compilation",
            "value": 4.342,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.52 irGeneration=0.695 irPasses.exceptionRegionPreparation=0.0176 backend=1.01 other=0.113"
          },
          {
            "name": "tbc-jit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query round all integer widths: compilation",
            "value": 9.435,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.16 irGeneration=1.42 irPasses.noThrowInference=0.00651 irPasses.exceptionRegionPreparation=0.0302 backend=1.55 other=0.144"
          },
          {
            "name": "tbc-jit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query string concat: compilation",
            "value": 5.78,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.26 irGeneration=1.09 irPasses.noThrowInference=0.00536 irPasses.exceptionRegionPreparation=0.0268 backend=1.27 other=0.127"
          },
          {
            "name": "tbc-jit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query filter on string concat: compilation",
            "value": 5.133,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.79 irGeneration=1.04 irPasses.exceptionRegionPreparation=0.0182 backend=1.14 other=0.121"
          },
          {
            "name": "tbc-jit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query varsized in list filter: compilation",
            "value": 4.2,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.33 irGeneration=0.735 irPasses.exceptionRegionPreparation=0.0198 backend=1.01 other=0.124"
          },
          {
            "name": "tbc-jit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested json scan: compilation",
            "value": 3.362,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.62 irGeneration=0.66 irPasses.exceptionRegionPreparation=0.0188 backend=0.944 other=0.114"
          },
          {
            "name": "tbc-jit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query widest schema scan: compilation",
            "value": 13241.638,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.1e+04 irGeneration=2.18e+03 irPasses.noThrowInference=0.486 irPasses.exceptionRegionPreparation=1.12 backend=46.1 other=4.23"
          },
          {
            "name": "tbc-jit query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: compilation",
            "value": 14.642,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=8.03 irGeneration=3.35 irPasses.noThrowInference=0.0141 irPasses.exceptionRegionPreparation=0.0829 backend=2.92 other=0.22"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling median of expression: compilation",
            "value": 11.477,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.31 irGeneration=2.58 irPasses.noThrowInference=0.0113 irPasses.exceptionRegionPreparation=0.0726 backend=2.27 other=0.212"
          },
          {
            "name": "tbc-jit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding group count: compilation",
            "value": 8.893,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.07 irGeneration=1.65 irPasses.noThrowInference=0.00876 irPasses.exceptionRegionPreparation=0.0249 backend=1.9 other=0.173"
          },
          {
            "name": "tbc-jit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query aggregation of union: compilation",
            "value": 5.929,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.99 irGeneration=1.18 irPasses.noThrowInference=0.00843 irPasses.exceptionRegionPreparation=0.0374 backend=1.54 other=0.205"
          },
          {
            "name": "tbc-jit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling left outer join: compilation",
            "value": 73.892,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.8 irGeneration=21.1 irPasses.noThrowInference=0.101 irPasses.exceptionRegionPreparation=0.657 backend=13.3 other=1.21"
          },
          {
            "name": "tbc-jit query tumbling left outer join: execution",
            "value": 52,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling full outer join: compilation",
            "value": 75.34,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38 irGeneration=21.7 irPasses.noThrowInference=0.116 irPasses.exceptionRegionPreparation=0.667 backend=13.4 other=1.29"
          },
          {
            "name": "tbc-jit query tumbling full outer join: execution",
            "value": 58,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding right outer join: compilation",
            "value": 74.375,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=38.1 irGeneration=20.9 irPasses.noThrowInference=0.0887 irPasses.exceptionRegionPreparation=0.648 backend=13.1 other=1.07"
          },
          {
            "name": "tbc-jit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding inner join: compilation",
            "value": 46.093,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=26 irGeneration=10.2 irPasses.noThrowInference=0.0413 irPasses.exceptionRegionPreparation=0.428 backend=8.88 other=0.594"
          },
          {
            "name": "tbc-jit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: compilation",
            "value": 42.677,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23.9 irGeneration=9.3 irPasses.noThrowInference=0.041 irPasses.exceptionRegionPreparation=0.418 backend=8.4 other=0.566"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query medical cast filter: compilation",
            "value": 51.911,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.9 irGeneration=9.5 irPasses.noThrowInference=0.0239 irPasses.exceptionRegionPreparation=0.0924 backend=4.96 other=0.401"
          },
          {
            "name": "tbc-jit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark scan: compilation",
            "value": 198.036,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=3.16 irGeneration=1.25 irPasses.noThrowInference=0.00543 irPasses.exceptionRegionPreparation=0.0237 cpp.loweringFromIR=1.21 cpp.compile=192 other=0.156"
          },
          {
            "name": "cpp query nexmark scan: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q1 map: compilation",
            "value": 138.166,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.85 irGeneration=0.452 irPasses.exceptionRegionPreparation=0.0176 cpp.loweringFromIR=0.661 cpp.compile=135 other=0.161"
          },
          {
            "name": "cpp query nexmark q1 map: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q2 filter: compilation",
            "value": 195.562,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=3.91 irGeneration=1.41 irPasses.noThrowInference=0.00569 irPasses.exceptionRegionPreparation=0.0245 cpp.loweringFromIR=1.29 cpp.compile=189 other=0.22"
          },
          {
            "name": "cpp query nexmark q2 filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: compilation",
            "value": 1514.167,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=28.7 irGeneration=13.6 irPasses.noThrowInference=0.0531 irPasses.exceptionRegionPreparation=0.454 cpp.loweringFromIR=9.12 cpp.compile=1.46e+03 backend=0.0187 other=0.976"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: execution",
            "value": 11,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: compilation",
            "value": 2693.413,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=79.1 irGeneration=47.4 irPasses.noThrowInference=0.201 irPasses.exceptionRegionPreparation=1.05 cpp.loweringFromIR=21.7 cpp.compile=2.54e+03 backend=0.011 other=2.19"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: execution",
            "value": 10,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: compilation",
            "value": 2409.084,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=67.8 irGeneration=39.9 irPasses.noThrowInference=0.168 irPasses.exceptionRegionPreparation=0.904 cpp.loweringFromIR=18.3 cpp.compile=2.28e+03 backend=0.0113 other=1.91"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb filter group sum: compilation",
            "value": 315.283,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.23 irGeneration=1.81 irPasses.noThrowInference=0.0101 irPasses.exceptionRegionPreparation=0.029 cpp.loweringFromIR=2.01 cpp.compile=303 backend=0.00617 other=0.221"
          },
          {
            "name": "cpp query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb varsized filter group count: compilation",
            "value": 305.461,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=8.41 irGeneration=2.47 irPasses.noThrowInference=0.00991 irPasses.exceptionRegionPreparation=0.0286 cpp.loweringFromIR=1.92 cpp.compile=292 backend=0.00611 other=0.234"
          },
          {
            "name": "cpp query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group avg: compilation",
            "value": 378.452,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=11.6 irGeneration=3.13 irPasses.noThrowInference=0.0135 irPasses.exceptionRegionPreparation=0.0419 cpp.loweringFromIR=2.88 cpp.compile=361 backend=0.00617 other=0.259"
          },
          {
            "name": "cpp query lrb sliding group avg: execution",
            "value": 99,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group count: compilation",
            "value": 371.458,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=2.56 irPasses.noThrowInference=0.0119 irPasses.exceptionRegionPreparation=0.0361 cpp.loweringFromIR=2.61 cpp.compile=354 backend=0.00656 other=0.247"
          },
          {
            "name": "cpp query lrb sliding group count: execution",
            "value": 44,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: compilation",
            "value": 319.003,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=8.69 irGeneration=1.9 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.029 cpp.loweringFromIR=2.07 cpp.compile=306 backend=0.00636 other=0.292"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: compilation",
            "value": 437.253,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=11.8 irGeneration=3.22 irPasses.noThrowInference=0.016 irPasses.exceptionRegionPreparation=0.0483 cpp.loweringFromIR=3.35 cpp.compile=419 backend=0.0065 other=0.263"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs range filter: compilation",
            "value": 194.459,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3.84 irGeneration=1.44 irPasses.noThrowInference=0.00563 irPasses.exceptionRegionPreparation=0.026 cpp.loweringFromIR=1.26 cpp.compile=188 other=0.227"
          },
          {
            "name": "cpp query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs union: compilation",
            "value": 348.39,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=3.41 irGeneration=0.998 irPasses.noThrowInference=0.00767 irPasses.exceptionRegionPreparation=0.0376 cpp.loweringFromIR=1.37 cpp.compile=342 backend=0.00866 other=0.299"
          },
          {
            "name": "cpp query debs union: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query wide arithmetic expression: compilation",
            "value": 141.969,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.87 irGeneration=0.607 irPasses.exceptionRegionPreparation=0.0207 cpp.loweringFromIR=0.669 cpp.compile=139 other=0.131"
          },
          {
            "name": "cpp query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested maps: compilation",
            "value": 158.486,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.69 irGeneration=0.679 irPasses.exceptionRegionPreparation=0.0177 cpp.loweringFromIR=0.899 cpp.compile=154 other=0.17"
          },
          {
            "name": "cpp query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query round all integer widths: compilation",
            "value": 237.593,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=6.13 irGeneration=1.38 irPasses.noThrowInference=0.00652 irPasses.exceptionRegionPreparation=0.0303 cpp.loweringFromIR=1.46 cpp.compile=228 other=0.236"
          },
          {
            "name": "cpp query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query string concat: compilation",
            "value": 189.7,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=3.34 irGeneration=1.08 irPasses.noThrowInference=0.00532 irPasses.exceptionRegionPreparation=0.0281 cpp.loweringFromIR=1.11 cpp.compile=184 other=0.151"
          },
          {
            "name": "cpp query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query filter on string concat: compilation",
            "value": 155.66,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.7 irGeneration=1.05 irPasses.exceptionRegionPreparation=0.0184 cpp.loweringFromIR=0.979 cpp.compile=151 other=0.141"
          },
          {
            "name": "cpp query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query varsized in list filter: compilation",
            "value": 149.974,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=2.2 irGeneration=0.75 irPasses.exceptionRegionPreparation=0.0198 cpp.loweringFromIR=0.805 cpp.compile=146 other=0.168"
          },
          {
            "name": "cpp query nested json scan: compilation",
            "value": 152.161,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.73 irGeneration=0.659 irPasses.exceptionRegionPreparation=0.019 cpp.loweringFromIR=0.713 cpp.compile=149 other=0.137"
          },
          {
            "name": "cpp query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query widest schema scan: compilation",
            "value": 18748.35,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=1.1e+04 irGeneration=2.5e+03 irPasses.noThrowInference=0.51 irPasses.exceptionRegionPreparation=1.28 cpp.loweringFromIR=42.6 cpp.compile=5.2e+03 backend=0.00515 other=5.09"
          },
          {
            "name": "cpp query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "cpp query tumbling all aggregates: compilation",
            "value": 420.608,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=7.95 irGeneration=3.43 irPasses.noThrowInference=0.0144 irPasses.exceptionRegionPreparation=0.0831 cpp.loweringFromIR=2.89 cpp.compile=406 backend=0.00642 other=0.288"
          },
          {
            "name": "cpp query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling median of expression: compilation",
            "value": 355.936,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=6.1 irGeneration=2.66 irPasses.noThrowInference=0.0116 irPasses.exceptionRegionPreparation=0.0754 cpp.loweringFromIR=2.07 cpp.compile=345 backend=0.00618 other=0.26"
          },
          {
            "name": "cpp query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding group count: compilation",
            "value": 280.029,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=5.11 irGeneration=1.67 irPasses.noThrowInference=0.00871 irPasses.exceptionRegionPreparation=0.0256 cpp.loweringFromIR=1.69 cpp.compile=271 backend=0.00594 other=0.199"
          },
          {
            "name": "cpp query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query aggregation of union: compilation",
            "value": 427.261,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=3 irGeneration=1.21 irPasses.noThrowInference=0.00924 irPasses.exceptionRegionPreparation=0.0456 cpp.loweringFromIR=1.32 cpp.compile=421 backend=0.0118 other=0.293"
          },
          {
            "name": "cpp query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling left outer join: compilation",
            "value": 1794.236,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=37.5 irGeneration=21.3 irPasses.noThrowInference=0.111 irPasses.exceptionRegionPreparation=0.642 cpp.loweringFromIR=13.3 cpp.compile=1.72e+03 backend=0.0105 other=1.39"
          },
          {
            "name": "cpp query tumbling left outer join: execution",
            "value": 21,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling full outer join: compilation",
            "value": 1842.778,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.8 irGeneration=19.7 irPasses.noThrowInference=0.0823 irPasses.exceptionRegionPreparation=0.623 cpp.loweringFromIR=12.8 cpp.compile=1.77e+03 backend=0.00988 other=1.23"
          },
          {
            "name": "cpp query tumbling full outer join: execution",
            "value": 23,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding right outer join: compilation",
            "value": 1787.201,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=36.4 irGeneration=19.9 irPasses.noThrowInference=0.0852 irPasses.exceptionRegionPreparation=0.642 cpp.loweringFromIR=13 cpp.compile=1.72e+03 backend=0.01 other=1.29"
          },
          {
            "name": "cpp query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding inner join: compilation",
            "value": 1224.943,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=24.7 irGeneration=9.96 irPasses.noThrowInference=0.0411 irPasses.exceptionRegionPreparation=0.449 cpp.loweringFromIR=8.81 cpp.compile=1.18e+03 backend=0.0103 other=0.746"
          },
          {
            "name": "cpp query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested join quoted identifiers: compilation",
            "value": 1161.276,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=23.5 irGeneration=9.18 irPasses.noThrowInference=0.0381 irPasses.exceptionRegionPreparation=0.421 cpp.loweringFromIR=8.13 cpp.compile=1.12e+03 backend=0.0102 other=0.682"
          },
          {
            "name": "cpp query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query medical cast filter: compilation",
            "value": 681.945,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=36.9 irGeneration=9.47 irPasses.noThrowInference=0.0264 irPasses.exceptionRegionPreparation=0.0901 cpp.loweringFromIR=5.06 cpp.compile=629 other=0.5"
          },
          {
            "name": "cpp query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: compilation",
            "value": 75.429,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds\npasses tracing=3.16 irGeneration=1.28 irPasses.noThrowInference=0.00545 irPasses.exceptionRegionPreparation=0.0232 asmjit.compile=3.32 mlir.loweringFromIR=3.02 mlir.pipeline=8.89 jit.codegen=37.3 jit.compile=54 other=0.686"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: execution",
            "value": 67,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: compilation",
            "value": 43.488,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.72 irGeneration=0.483 irPasses.exceptionRegionPreparation=0.0179 asmjit.compile=1.7 mlir.loweringFromIR=1.86 mlir.pipeline=5.51 jit.codegen=20.2 jit.compile=30.6 other=0.566"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: execution",
            "value": 39,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: compilation",
            "value": 79.895,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds\npasses tracing=3.97 irGeneration=1.44 irPasses.noThrowInference=0.00571 irPasses.exceptionRegionPreparation=0.0241 asmjit.compile=3.55 mlir.loweringFromIR=3.17 mlir.pipeline=9.47 jit.codegen=39.2 jit.compile=56.5 other=0.72"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: execution",
            "value": 70,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 1159.332,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=41.5 irGeneration=13.4 irPasses.noThrowInference=0.0601 irPasses.exceptionRegionPreparation=0.469 asmjit.compile=40.5 mlir.loweringFromIR=49.4 mlir.pipeline=254 llvm.optimizerBuild=0.0381 jit.codegen=410 jit.compile=752 other=5.63"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: execution",
            "value": 338,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: compilation",
            "value": 1586.394,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds\npasses tracing=88.4 irGeneration=49.8 irPasses.noThrowInference=0.212 irPasses.exceptionRegionPreparation=1.08 asmjit.compile=166 mlir.loweringFromIR=79.4 mlir.pipeline=372 llvm.optimizerBuild=0.025 jit.codegen=480 jit.compile=803 other=9.88"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: execution",
            "value": 715,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 1392.393,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds\npasses tracing=75.2 irGeneration=42.5 irPasses.noThrowInference=0.177 irPasses.exceptionRegionPreparation=0.977 asmjit.compile=135 mlir.loweringFromIR=67 mlir.pipeline=293 llvm.optimizerBuild=0.022 jit.codegen=483 jit.compile=793 other=8.48"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: execution",
            "value": 607,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: compilation",
            "value": 139.034,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=7.99 irGeneration=1.81 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.028 asmjit.compile=4.41 mlir.loweringFromIR=4.84 mlir.pipeline=13.1 llvm.optimizerBuild=0.00686 jit.codegen=61.3 jit.compile=103 other=1.19"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: execution",
            "value": 83,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: compilation",
            "value": 139.867,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds\npasses tracing=8.29 irGeneration=2.42 irPasses.noThrowInference=0.00967 irPasses.exceptionRegionPreparation=0.0282 asmjit.compile=4.35 mlir.loweringFromIR=4.6 mlir.pipeline=12.8 llvm.optimizerBuild=0.00926 jit.codegen=61.2 jit.compile=104 other=1.18"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: execution",
            "value": 78,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: compilation",
            "value": 195.43,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=11.1 irGeneration=3.2 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.0413 asmjit.compile=6.65 mlir.loweringFromIR=8.53 mlir.pipeline=24.3 llvm.optimizerBuild=0.00894 jit.codegen=73.4 jit.compile=138 other=1.35"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: execution",
            "value": 118,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: compilation",
            "value": 191.925,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds\npasses tracing=11.2 irGeneration=2.62 irPasses.noThrowInference=0.012 irPasses.exceptionRegionPreparation=0.0368 asmjit.compile=5.19 mlir.loweringFromIR=7.59 mlir.pipeline=21.2 llvm.optimizerBuild=0.00961 jit.codegen=75.2 jit.compile=140 other=1.31"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: execution",
            "value": 117,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: compilation",
            "value": 143.432,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds\npasses tracing=8.39 irGeneration=1.85 irPasses.noThrowInference=0.00992 irPasses.exceptionRegionPreparation=0.0285 asmjit.compile=4.83 mlir.loweringFromIR=6.29 mlir.pipeline=13.6 llvm.optimizerBuild=0.00796 jit.codegen=62.8 jit.compile=105 other=1.21"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: execution",
            "value": 86,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: compilation",
            "value": 206.55,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds\npasses tracing=11.5 irGeneration=3.26 irPasses.noThrowInference=0.0158 irPasses.exceptionRegionPreparation=0.0474 asmjit.compile=8.21 mlir.loweringFromIR=8.94 mlir.pipeline=22.3 llvm.optimizerBuild=0.00999 jit.codegen=89.2 jit.compile=145 other=1.45"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: execution",
            "value": 97,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: compilation",
            "value": 77.874,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds\npasses tracing=3.79 irGeneration=1.45 irPasses.noThrowInference=0.00575 irPasses.exceptionRegionPreparation=0.026 asmjit.compile=3.45 mlir.loweringFromIR=3.11 mlir.pipeline=9.22 jit.codegen=38.3 jit.compile=55.2 other=0.708"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: execution",
            "value": 69,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: compilation",
            "value": 126.76,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds\npasses tracing=3.66 irGeneration=0.988 irPasses.noThrowInference=0.00807 irPasses.exceptionRegionPreparation=0.0443 asmjit.compile=3.43 mlir.loweringFromIR=5.02 mlir.pipeline=15.7 llvm.optimizerBuild=0.0107 jit.codegen=58.7 jit.compile=92.5 other=1.5"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: execution",
            "value": 42,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: compilation",
            "value": 48.147,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds\npasses tracing=1.97 irGeneration=0.601 irPasses.exceptionRegionPreparation=0.0215 asmjit.compile=1.71 mlir.loweringFromIR=1.89 mlir.pipeline=5.3 jit.codegen=23.7 jit.compile=35.1 other=0.549"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: execution",
            "value": 44,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: compilation",
            "value": 55.317,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds\npasses tracing=2.58 irGeneration=0.696 irPasses.exceptionRegionPreparation=0.0178 asmjit.compile=2.22 mlir.loweringFromIR=2.14 mlir.pipeline=6.05 jit.codegen=27.2 jit.compile=40 other=0.59"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: execution",
            "value": 49,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: compilation",
            "value": 92.849,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds\npasses tracing=6.09 irGeneration=1.38 irPasses.noThrowInference=0.00687 irPasses.exceptionRegionPreparation=0.0302 asmjit.compile=4.13 mlir.loweringFromIR=3.86 mlir.pipeline=11 jit.codegen=44.1 jit.compile=64.5 other=0.757"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: execution",
            "value": 81,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: compilation",
            "value": 68.308,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=3.42 irGeneration=1.11 irPasses.noThrowInference=0.00517 irPasses.exceptionRegionPreparation=0.027 asmjit.compile=2.97 mlir.loweringFromIR=2.77 mlir.pipeline=8.41 jit.codegen=33.2 jit.compile=47.8 other=0.668"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: execution",
            "value": 61,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: compilation",
            "value": 58.727,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds\npasses tracing=2.93 irGeneration=1.04 irPasses.exceptionRegionPreparation=0.0184 asmjit.compile=2.51 mlir.loweringFromIR=2.42 mlir.pipeline=6.88 jit.codegen=27.9 jit.compile=41.3 other=0.618"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: execution",
            "value": 52,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: compilation",
            "value": 53.91,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds\npasses tracing=2.2 irGeneration=0.751 irPasses.exceptionRegionPreparation=0.02 asmjit.compile=2.18 mlir.loweringFromIR=2.13 mlir.pipeline=6.01 jit.codegen=26.1 jit.compile=38.9 other=0.578"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: execution",
            "value": 48,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: compilation",
            "value": 53.424,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds\npasses tracing=1.63 irGeneration=0.661 irPasses.exceptionRegionPreparation=0.0189 asmjit.compile=2.14 mlir.loweringFromIR=1.97 mlir.pipeline=5.72 jit.codegen=27.7 jit.compile=39.5 other=0.561"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: execution",
            "value": 48,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: compilation",
            "value": 17598.544,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds\npasses tracing=1.1e+04 irGeneration=2.32e+03 irPasses.noThrowInference=0.466 irPasses.exceptionRegionPreparation=0.964 asmjit.compile=575 mlir.loweringFromIR=118 mlir.pipeline=490 llvm.optimizerBuild=0.00966 jit.codegen=2.44e+03 jit.compile=3.09e+03 other=22.2"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: execution",
            "value": 3558,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: compilation",
            "value": 199.706,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds\npasses tracing=7.67 irGeneration=3.33 irPasses.noThrowInference=0.0143 irPasses.exceptionRegionPreparation=0.0835 asmjit.compile=7.26 mlir.loweringFromIR=6.87 mlir.pipeline=19.8 llvm.optimizerBuild=0.00809 jit.codegen=94.3 jit.compile=151 other=1.35"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: execution",
            "value": 90,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: compilation",
            "value": 181.738,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds\npasses tracing=5.95 irGeneration=2.63 irPasses.noThrowInference=0.011 irPasses.exceptionRegionPreparation=0.0754 asmjit.compile=5.57 mlir.loweringFromIR=5.43 mlir.pipeline=16.2 llvm.optimizerBuild=0.00755 jit.codegen=91.4 jit.compile=142 other=1.27"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: execution",
            "value": 85,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: compilation",
            "value": 121.248,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds\npasses tracing=4.85 irGeneration=1.67 irPasses.noThrowInference=0.00845 irPasses.exceptionRegionPreparation=0.0254 asmjit.compile=3.6 mlir.loweringFromIR=3.92 mlir.pipeline=10.6 llvm.optimizerBuild=0.00875 jit.codegen=55.3 jit.compile=93.3 other=1.13"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: execution",
            "value": 68,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: compilation",
            "value": 185.601,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds\npasses tracing=3.61 irGeneration=1.16 irPasses.noThrowInference=0.00975 irPasses.exceptionRegionPreparation=0.048 asmjit.compile=3.96 mlir.loweringFromIR=5.43 mlir.pipeline=18.1 llvm.optimizerBuild=0.0171 jit.codegen=87.5 jit.compile=146 other=1.91"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: execution",
            "value": 46,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: compilation",
            "value": 1115.462,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=41.1 irGeneration=20.4 irPasses.noThrowInference=0.107 irPasses.exceptionRegionPreparation=0.672 asmjit.compile=72.7 mlir.loweringFromIR=50.1 mlir.pipeline=233 llvm.optimizerBuild=0.0228 jit.codegen=414 jit.compile=687 other=5.69"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: execution",
            "value": 551,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: compilation",
            "value": 1188.98,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=41.8 irGeneration=20.9 irPasses.noThrowInference=0.0861 irPasses.exceptionRegionPreparation=0.67 asmjit.compile=76.4 mlir.loweringFromIR=49.4 mlir.pipeline=224 llvm.optimizerBuild=0.0248 jit.codegen=466 jit.compile=767 other=5.95"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: execution",
            "value": 525,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: compilation",
            "value": 1109.599,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=41.5 irGeneration=20.3 irPasses.noThrowInference=0.092 irPasses.exceptionRegionPreparation=0.665 asmjit.compile=71.8 mlir.loweringFromIR=49.1 mlir.pipeline=220 llvm.optimizerBuild=0.0223 jit.codegen=419 jit.compile=693 other=5.75"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: execution",
            "value": 533,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: compilation",
            "value": 711.561,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds\npasses tracing=28.4 irGeneration=9.16 irPasses.noThrowInference=0.0442 irPasses.exceptionRegionPreparation=0.453 asmjit.compile=29.6 mlir.loweringFromIR=34.3 mlir.pipeline=130 llvm.optimizerBuild=0.022 jit.codegen=236 jit.compile=473 other=3.72"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: execution",
            "value": 238,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: compilation",
            "value": 692.571,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds\npasses tracing=27 irGeneration=9.35 irPasses.noThrowInference=0.0456 irPasses.exceptionRegionPreparation=0.451 asmjit.compile=30.1 mlir.loweringFromIR=32.7 mlir.pipeline=115 llvm.optimizerBuild=0.0218 jit.codegen=240 jit.compile=471 other=3.86"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: execution",
            "value": 213,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: compilation",
            "value": 244.118,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=37.4 irGeneration=9.74 irPasses.noThrowInference=0.0277 irPasses.exceptionRegionPreparation=0.0904 asmjit.compile=23.4 mlir.loweringFromIR=11.7 mlir.pipeline=37.5 llvm.optimizerBuild=0.00675 jit.codegen=81.7 jit.compile=122 other=1.76"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: execution",
            "value": 171,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir suite compilation: total",
            "value": 122106.201,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation: median per pipeline",
            "value": 49.623,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: backend.totalMs",
            "value": 99954.036,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: frontend.totalMs",
            "value": 21428.855,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irGeneration.ms",
            "value": 3691.58,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 51.801,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.noThrowInference.ms",
            "value": 10.1,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.totalMs",
            "value": 64.014,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.codegen.ms",
            "value": 57241.998,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.compile.ms",
            "value": 81609.962,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: llvm.optimizerBuild.ms",
            "value": 2.807,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.loweringFromIR.ms",
            "value": 3354.275,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.pipeline.ms",
            "value": 14481.533,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite compilation phase: tracing.ms",
            "value": 17643.837,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "mlir suite execution: geometric mean per query",
            "value": 1.588,
            "unit": "ms",
            "extra": "259 queries"
          },
          {
            "name": "mlir suite execution: benchmark_small/ geometric mean",
            "value": 2.817,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "mlir suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "mlir suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "27 queries"
          },
          {
            "name": "mlir suite execution: function/ geometric mean",
            "value": 1.042,
            "unit": "ms",
            "extra": "58 queries"
          },
          {
            "name": "mlir suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "mlir suite execution: inference/ geometric mean",
            "value": 3.224,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "16 queries"
          },
          {
            "name": "mlir suite execution: operator/ geometric mean",
            "value": 1.371,
            "unit": "ms",
            "extra": "69 queries"
          },
          {
            "name": "mlir suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "mlir suite execution: regression/ geometric mean",
            "value": 1.334,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "mlir suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "mlir suite execution: sources/ geometric mean",
            "value": 25.847,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "mlir suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "asmjit suite compilation: total",
            "value": 29530.695,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation: median per pipeline",
            "value": 4.06,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: asmjit.compile.ms",
            "value": 8252.453,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: backend.totalMs",
            "value": 8253.936,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: frontend.totalMs",
            "value": 21183.057,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irGeneration.ms",
            "value": 3505.182,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 48.557,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.473,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.totalMs",
            "value": 59.795,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: tracing.ms",
            "value": 17590.153,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "asmjit suite execution: geometric mean per query",
            "value": 2.169,
            "unit": "ms",
            "extra": "166 queries"
          },
          {
            "name": "asmjit suite execution: benchmark_small/ geometric mean",
            "value": 2.557,
            "unit": "ms",
            "extra": "28 queries"
          },
          {
            "name": "asmjit suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: formatter/ geometric mean",
            "value": 1.374,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "asmjit suite execution: function/ geometric mean",
            "value": 1.165,
            "unit": "ms",
            "extra": "32 queries"
          },
          {
            "name": "asmjit suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "asmjit suite execution: inference/ geometric mean",
            "value": 3.6,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "12 queries"
          },
          {
            "name": "asmjit suite execution: operator/ geometric mean",
            "value": 1.672,
            "unit": "ms",
            "extra": "45 queries"
          },
          {
            "name": "asmjit suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: regression/ geometric mean",
            "value": 4.183,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "asmjit suite execution: sources/ geometric mean",
            "value": 65.112,
            "unit": "ms",
            "extra": "14 queries"
          },
          {
            "name": "asmjit suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "tbc suite compilation: total",
            "value": 22819.13,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation: median per pipeline",
            "value": 3.506,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: backend.totalMs",
            "value": 1551.6,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: frontend.totalMs",
            "value": 21179.907,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irGeneration.ms",
            "value": 3530.661,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 49.642,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.606,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.totalMs",
            "value": 60.953,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite compilation phase: tracing.ms",
            "value": 17560.281,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "tbc suite execution: geometric mean per query",
            "value": 2.336,
            "unit": "ms",
            "extra": "176 queries"
          },
          {
            "name": "tbc suite execution: benchmark_small/ geometric mean",
            "value": 6.638,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "tbc suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "tbc suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "tbc suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "13 queries"
          },
          {
            "name": "tbc suite execution: function/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "32 queries"
          },
          {
            "name": "tbc suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "tbc suite execution: inference/ geometric mean",
            "value": 3.722,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "19 queries"
          },
          {
            "name": "tbc suite execution: operator/ geometric mean",
            "value": 1.737,
            "unit": "ms",
            "extra": "48 queries"
          },
          {
            "name": "tbc suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "tbc suite execution: regression/ geometric mean",
            "value": 2.01,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "tbc suite execution: sources/ geometric mean",
            "value": 90.058,
            "unit": "ms",
            "extra": "13 queries"
          },
          {
            "name": "tbc suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "cpp suite compilation: total",
            "value": 242153.284,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation: median per pipeline",
            "value": 143.774,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: backend.totalMs",
            "value": 220560.504,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.compile.ms",
            "value": 219148.827,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.loweringFromIR.ms",
            "value": 1409.236,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: frontend.totalMs",
            "value": 21473.94,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irGeneration.ms",
            "value": 3546.327,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 50.228,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.702,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.totalMs",
            "value": 62.136,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite compilation phase: tracing.ms",
            "value": 17835.665,
            "unit": "ms",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite generated code: ir.operations",
            "value": 2585647,
            "unit": "ops",
            "extra": "838 pipelines"
          },
          {
            "name": "cpp suite execution: geometric mean per query",
            "value": 1.654,
            "unit": "ms",
            "extra": "253 queries"
          },
          {
            "name": "cpp suite execution: benchmark_small/ geometric mean",
            "value": 3.54,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "cpp suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "cpp suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "19 queries"
          },
          {
            "name": "cpp suite execution: function/ geometric mean",
            "value": 1.037,
            "unit": "ms",
            "extra": "58 queries"
          },
          {
            "name": "cpp suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "cpp suite execution: inference/ geometric mean",
            "value": 4.12,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "cpp suite execution: operator/ geometric mean",
            "value": 1.325,
            "unit": "ms",
            "extra": "76 queries"
          },
          {
            "name": "cpp suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "cpp suite execution: regression/ geometric mean",
            "value": 1.472,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "cpp suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "cpp suite execution: sources/ geometric mean",
            "value": 21.695,
            "unit": "ms",
            "extra": "19 queries"
          },
          {
            "name": "cpp suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "name": "Philipp Grulich",
            "username": "PhilippGrulich",
            "email": "philippgrulich@hotmail.de"
          },
          "committer": {
            "name": "GitHub",
            "username": "web-flow",
            "email": "noreply@github.com"
          },
          "id": "fbab708e92efc884974f2231e80dea41dc38084b",
          "message": "Fix the NebulaStream job: fmt include, ambiguous memcmp, untimed benchmark queries (#563)",
          "timestamp": "2026-12-11T16:29:00Z",
          "url": "https://github.com/nebulastream/nautilus/commit/fbab708e92efc884974f2231e80dea41dc38084b"
        },
        "date": 1797651326403,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "mlir query nexmark scan: compilation",
            "value": 58.109,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=2.54 irGeneration=1.15 irPasses.noThrowInference=0.00594 irPasses.exceptionRegionPreparation=0.0215 mlir.loweringFromIR=2.45 mlir.pipeline=6.88 jit.codegen=29 jit.compile=43.6 other=0.541"
          },
          {
            "name": "mlir query nexmark scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q1 map: compilation",
            "value": 34.246,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.37 irGeneration=0.4 irPasses.exceptionRegionPreparation=0.0174 mlir.loweringFromIR=1.53 mlir.pipeline=4.16 jit.codegen=16.2 jit.compile=25.4 other=0.449"
          },
          {
            "name": "mlir query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q2 filter: compilation",
            "value": 60.133,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=2.9 irGeneration=1.23 irPasses.noThrowInference=0.00615 irPasses.exceptionRegionPreparation=0.0235 mlir.loweringFromIR=2.51 mlir.pipeline=7.25 jit.codegen=30.1 jit.compile=44.8 other=0.681"
          },
          {
            "name": "mlir query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 426.705,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=13.1 irGeneration=4.97 irPasses.noThrowInference=0.0342 irPasses.exceptionRegionPreparation=0.175 mlir.loweringFromIR=11.4 mlir.pipeline=40.5 llvm.optimizerBuild=0.0157 jit.codegen=208 jit.compile=349 other=3.17"
          },
          {
            "name": "mlir query nexmark q5 sliding aggregation join: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: compilation",
            "value": 628.335,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=26.6 irGeneration=11.1 irPasses.noThrowInference=0.0507 irPasses.exceptionRegionPreparation=0.287 mlir.loweringFromIR=17.7 mlir.pipeline=72.2 llvm.optimizerBuild=0.00962 jit.codegen=309 jit.compile=494 other=3.66"
          },
          {
            "name": "mlir query nexmark q8 tumbling join: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 579.216,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=23.7 irGeneration=9.64 irPasses.noThrowInference=0.0495 irPasses.exceptionRegionPreparation=0.28 mlir.loweringFromIR=16.7 mlir.pipeline=65.8 llvm.optimizerBuild=0.0105 jit.codegen=287 jit.compile=457 other=3.57"
          },
          {
            "name": "mlir query nexmark q8 tumbling join varsized: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb filter group sum: compilation",
            "value": 104.749,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=5.91 irGeneration=1.33 irPasses.noThrowInference=0.01 irPasses.exceptionRegionPreparation=0.0286 mlir.loweringFromIR=3.09 mlir.pipeline=10.2 llvm.optimizerBuild=0.00533 jit.codegen=47.1 jit.compile=81.2 other=1.14"
          },
          {
            "name": "mlir query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query ysb varsized filter group count: compilation",
            "value": 103.543,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=6.16 irGeneration=1.81 irPasses.noThrowInference=0.0102 irPasses.exceptionRegionPreparation=0.0274 mlir.loweringFromIR=3.07 mlir.pipeline=10.1 llvm.optimizerBuild=0.00536 jit.codegen=46.4 jit.compile=79.8 other=1.01"
          },
          {
            "name": "mlir query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group avg: compilation",
            "value": 130.152,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.54 irGeneration=2.67 irPasses.noThrowInference=0.0173 irPasses.exceptionRegionPreparation=0.0408 mlir.loweringFromIR=4.47 mlir.pipeline=13.8 llvm.optimizerBuild=0.00592 jit.codegen=56.4 jit.compile=98.4 other=1.31"
          },
          {
            "name": "mlir query lrb sliding group avg: execution",
            "value": 35,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query lrb sliding group count: compilation",
            "value": 131.242,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=8.17 irGeneration=1.99 irPasses.noThrowInference=0.014 irPasses.exceptionRegionPreparation=0.0336 mlir.loweringFromIR=3.88 mlir.pipeline=11.8 llvm.optimizerBuild=0.00598 jit.codegen=58.4 jit.compile=103 other=1.38"
          },
          {
            "name": "mlir query lrb sliding group count: execution",
            "value": 20,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: compilation",
            "value": 105.823,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=6.2 irGeneration=1.37 irPasses.noThrowInference=0.0102 irPasses.exceptionRegionPreparation=0.0289 mlir.loweringFromIR=3.27 mlir.pipeline=10.5 llvm.optimizerBuild=0.00507 jit.codegen=48.4 jit.compile=81.8 other=1.12"
          },
          {
            "name": "mlir query cluster monitoring sliding group sum: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: compilation",
            "value": 145.653,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=8.47 irGeneration=2.54 irPasses.noThrowInference=0.0181 irPasses.exceptionRegionPreparation=0.0451 mlir.loweringFromIR=5.26 mlir.pipeline=16.2 llvm.optimizerBuild=0.00544 jit.codegen=67.7 jit.compile=111 other=1.5"
          },
          {
            "name": "mlir query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs range filter: compilation",
            "value": 59.515,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=3 irGeneration=1.29 irPasses.noThrowInference=0.00635 irPasses.exceptionRegionPreparation=0.0246 mlir.loweringFromIR=2.47 mlir.pipeline=6.99 jit.codegen=30.2 jit.compile=44.7 other=0.728"
          },
          {
            "name": "mlir query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query debs union: compilation",
            "value": 76.841,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=2.51 irGeneration=0.735 irPasses.noThrowInference=0.00839 irPasses.exceptionRegionPreparation=0.0358 mlir.loweringFromIR=2.64 mlir.pipeline=8.55 llvm.optimizerBuild=0.0078 jit.codegen=36.8 jit.compile=58.8 other=1.44"
          },
          {
            "name": "mlir query debs union: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query wide arithmetic expression: compilation",
            "value": 37.272,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.51 irGeneration=0.524 irPasses.exceptionRegionPreparation=0.0193 mlir.loweringFromIR=1.56 mlir.pipeline=3.99 jit.codegen=18.5 jit.compile=28.4 other=0.476"
          },
          {
            "name": "mlir query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested maps: compilation",
            "value": 42.565,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=1.93 irGeneration=0.6 irPasses.exceptionRegionPreparation=0.0165 mlir.loweringFromIR=1.73 mlir.pipeline=4.62 jit.codegen=21.5 jit.compile=32.5 other=0.537"
          },
          {
            "name": "mlir query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query round all integer widths: compilation",
            "value": 69.717,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=4.52 irGeneration=1.16 irPasses.noThrowInference=0.00839 irPasses.exceptionRegionPreparation=0.0295 mlir.loweringFromIR=2.99 mlir.pipeline=8.38 jit.codegen=33.6 jit.compile=51.1 other=0.696"
          },
          {
            "name": "mlir query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query string concat: compilation",
            "value": 51.661,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=2.5 irGeneration=0.939 irPasses.noThrowInference=0.00523 irPasses.exceptionRegionPreparation=0.0241 mlir.loweringFromIR=2.22 mlir.pipeline=6.37 jit.codegen=25.9 jit.compile=38.4 other=0.659"
          },
          {
            "name": "mlir query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query filter on string concat: compilation",
            "value": 45.562,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.13 irGeneration=0.951 irPasses.exceptionRegionPreparation=0.0174 mlir.loweringFromIR=2.12 mlir.pipeline=5.17 jit.codegen=22.2 jit.compile=33.9 other=0.573"
          },
          {
            "name": "mlir query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query varsized in list filter: compilation",
            "value": 43.597,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=1.73 irGeneration=0.674 irPasses.exceptionRegionPreparation=0.0194 mlir.loweringFromIR=1.83 mlir.pipeline=4.79 jit.codegen=21.5 jit.compile=33.1 other=0.584"
          },
          {
            "name": "mlir query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested json scan: compilation",
            "value": 42.191,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.29 irGeneration=0.588 irPasses.exceptionRegionPreparation=0.018 mlir.loweringFromIR=1.62 mlir.pipeline=4.39 jit.codegen=22.4 jit.compile=33 other=0.541"
          },
          {
            "name": "mlir query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "mlir query widest schema scan: compilation",
            "value": 13257.675,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=9.51e+03 irGeneration=1.31e+03 irPasses.noThrowInference=0.453 irPasses.exceptionRegionPreparation=1.02 mlir.loweringFromIR=61.9 mlir.pipeline=238 llvm.optimizerBuild=0.0107 jit.codegen=1.68e+03 jit.compile=2.11e+03 other=18.2"
          },
          {
            "name": "mlir query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "mlir query tumbling all aggregates: compilation",
            "value": 149.034,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=5.99 irGeneration=2.68 irPasses.noThrowInference=0.0154 irPasses.exceptionRegionPreparation=0.0766 mlir.loweringFromIR=4.8 mlir.pipeline=15.1 llvm.optimizerBuild=0.0055 jit.codegen=72.5 jit.compile=118 other=1.47"
          },
          {
            "name": "mlir query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling median of expression: compilation",
            "value": 136.163,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=4.58 irGeneration=2.1 irPasses.noThrowInference=0.0131 irPasses.exceptionRegionPreparation=0.0705 mlir.loweringFromIR=3.95 mlir.pipeline=12.4 llvm.optimizerBuild=0.00595 jit.codegen=69.1 jit.compile=110 other=1.33"
          },
          {
            "name": "mlir query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding group count: compilation",
            "value": 89.71,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=3.88 irGeneration=1.28 irPasses.noThrowInference=0.0095 irPasses.exceptionRegionPreparation=0.0251 mlir.loweringFromIR=2.69 mlir.pipeline=8.06 llvm.optimizerBuild=0.00548 jit.codegen=41.7 jit.compile=71.5 other=1.14"
          },
          {
            "name": "mlir query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir query aggregation of union: compilation",
            "value": 101.509,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.13 irGeneration=0.865 irPasses.noThrowInference=0.0102 irPasses.exceptionRegionPreparation=0.0388 mlir.loweringFromIR=2.78 mlir.pipeline=9.18 llvm.optimizerBuild=0.00996 jit.codegen=48.8 jit.compile=82.5 other=1.65"
          },
          {
            "name": "mlir query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling left outer join: compilation",
            "value": 546.645,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17 irGeneration=7.37 irPasses.noThrowInference=0.0445 irPasses.exceptionRegionPreparation=0.263 mlir.loweringFromIR=15.1 mlir.pipeline=59 llvm.optimizerBuild=0.0103 jit.codegen=276 jit.compile=443 other=3.29"
          },
          {
            "name": "mlir query tumbling left outer join: execution",
            "value": 9,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query tumbling full outer join: compilation",
            "value": 568.273,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17.1 irGeneration=7.32 irPasses.noThrowInference=0.044 irPasses.exceptionRegionPreparation=0.275 mlir.loweringFromIR=15.3 mlir.pipeline=59.2 llvm.optimizerBuild=0.0091 jit.codegen=288 jit.compile=461 other=3.24"
          },
          {
            "name": "mlir query tumbling full outer join: execution",
            "value": 10,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding right outer join: compilation",
            "value": 544.829,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17 irGeneration=7.14 irPasses.noThrowInference=0.0407 irPasses.exceptionRegionPreparation=0.259 mlir.loweringFromIR=15.1 mlir.pipeline=59.3 llvm.optimizerBuild=0.0106 jit.codegen=278 jit.compile=441 other=3.66"
          },
          {
            "name": "mlir query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query sliding inner join: compilation",
            "value": 353.655,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=12.9 irGeneration=4.3 irPasses.noThrowInference=0.0291 irPasses.exceptionRegionPreparation=0.197 mlir.loweringFromIR=11.1 mlir.pipeline=40.3 llvm.optimizerBuild=0.00883 jit.codegen=161 jit.compile=281 other=2.49"
          },
          {
            "name": "mlir query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query nested join quoted identifiers: compilation",
            "value": 365.418,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=12.8 irGeneration=4.16 irPasses.noThrowInference=0.0345 irPasses.exceptionRegionPreparation=0.194 mlir.loweringFromIR=11.4 mlir.pipeline=39.3 llvm.optimizerBuild=0.00984 jit.codegen=161 jit.compile=278 other=2.94"
          },
          {
            "name": "mlir query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "mlir query medical cast filter: compilation",
            "value": 166.519,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=27 irGeneration=7.93 irPasses.noThrowInference=0.0267 irPasses.exceptionRegionPreparation=0.0782 mlir.loweringFromIR=7.08 mlir.pipeline=28.3 jit.codegen=59.1 jit.compile=91.1 other=1.71"
          },
          {
            "name": "mlir query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark scan: compilation",
            "value": 6.742,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=2.53 irGeneration=1.1 irPasses.noThrowInference=0.00575 irPasses.exceptionRegionPreparation=0.0224 asmjit.compile=2.91 backend=0.041 other=0.125"
          },
          {
            "name": "asmjit query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q1 map: compilation",
            "value": 3.345,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.32 irGeneration=0.412 irPasses.exceptionRegionPreparation=0.0162 asmjit.compile=1.45 backend=0.043 other=0.099"
          },
          {
            "name": "asmjit query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q2 filter: compilation",
            "value": 7.4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=2.85 irGeneration=1.22 irPasses.noThrowInference=0.00576 irPasses.exceptionRegionPreparation=0.0233 asmjit.compile=2.93 backend=0.0381 other=0.131"
          },
          {
            "name": "asmjit query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: compilation",
            "value": 30.948,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=13.5 irGeneration=5.42 irPasses.noThrowInference=0.0315 irPasses.exceptionRegionPreparation=0.173 asmjit.compile=11.6 backend=0.0454 other=0.393"
          },
          {
            "name": "asmjit query nexmark q5 sliding aggregation join: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: compilation",
            "value": 61.682,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=26.7 irGeneration=11.2 irPasses.noThrowInference=0.0528 irPasses.exceptionRegionPreparation=0.301 asmjit.compile=22.8 backend=0.0459 other=0.493"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: compilation",
            "value": 54.85,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=23 irGeneration=9.49 irPasses.noThrowInference=0.0506 irPasses.exceptionRegionPreparation=0.277 asmjit.compile=21.2 backend=0.0484 other=0.481"
          },
          {
            "name": "asmjit query nexmark q8 tumbling join varsized: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb filter group sum: compilation",
            "value": 11.58,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=5.98 irGeneration=1.54 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0271 asmjit.compile=3.78 backend=0.0393 other=0.171"
          },
          {
            "name": "asmjit query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query ysb varsized filter group count: compilation",
            "value": 12.066,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=6.21 irGeneration=2.03 irPasses.noThrowInference=0.0103 irPasses.exceptionRegionPreparation=0.0285 asmjit.compile=3.57 backend=0.04 other=0.179"
          },
          {
            "name": "asmjit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group avg: compilation",
            "value": 16.764,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.23 irGeneration=2.68 irPasses.noThrowInference=0.0163 irPasses.exceptionRegionPreparation=0.0381 asmjit.compile=5.54 backend=0.0424 other=0.188"
          },
          {
            "name": "asmjit query lrb sliding group avg: execution",
            "value": 42,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query lrb sliding group count: compilation",
            "value": 14.982,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=8.25 irGeneration=2.14 irPasses.noThrowInference=0.0123 irPasses.exceptionRegionPreparation=0.0336 asmjit.compile=4.31 backend=0.0416 other=0.184"
          },
          {
            "name": "asmjit query lrb sliding group count: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: compilation",
            "value": 12.099,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=6.33 irGeneration=1.52 irPasses.noThrowInference=0.0111 irPasses.exceptionRegionPreparation=0.0269 asmjit.compile=4.01 backend=0.045 other=0.162"
          },
          {
            "name": "asmjit query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: compilation",
            "value": 17.982,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=8.16 irGeneration=2.72 irPasses.noThrowInference=0.0193 irPasses.exceptionRegionPreparation=0.0439 asmjit.compile=6.88 backend=0.0421 other=0.189"
          },
          {
            "name": "asmjit query manufacturing sliding multi aggregate: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs range filter: compilation",
            "value": 7.425,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=2.92 irGeneration=1.28 irPasses.noThrowInference=0.00611 irPasses.exceptionRegionPreparation=0.0244 asmjit.compile=3.02 backend=0.0416 other=0.129"
          },
          {
            "name": "asmjit query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query debs union: compilation",
            "value": 5.88,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=2.36 irGeneration=0.743 irPasses.noThrowInference=0.00742 irPasses.exceptionRegionPreparation=0.0331 asmjit.compile=2.49 backend=0.0434 other=0.165"
          },
          {
            "name": "asmjit query debs union: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query wide arithmetic expression: compilation",
            "value": 3.709,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.49 irGeneration=0.533 irPasses.exceptionRegionPreparation=0.0189 asmjit.compile=1.49 backend=0.0399 other=0.104"
          },
          {
            "name": "asmjit query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested maps: compilation",
            "value": 4.791,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.04 irGeneration=0.651 irPasses.exceptionRegionPreparation=0.0172 asmjit.compile=1.96 backend=0.0408 other=0.113"
          },
          {
            "name": "asmjit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query round all integer widths: compilation",
            "value": 9.597,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=4.56 irGeneration=1.21 irPasses.noThrowInference=0.00763 irPasses.exceptionRegionPreparation=0.0274 asmjit.compile=3.56 backend=0.0425 other=0.136"
          },
          {
            "name": "asmjit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query string concat: compilation",
            "value": 6.299,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=2.59 irGeneration=1.01 irPasses.noThrowInference=0.00548 irPasses.exceptionRegionPreparation=0.0248 asmjit.compile=2.57 backend=0.0396 other=0.131"
          },
          {
            "name": "asmjit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query filter on string concat: compilation",
            "value": 5.311,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.08 irGeneration=0.918 irPasses.exceptionRegionPreparation=0.0174 asmjit.compile=2.14 backend=0.0397 other=0.118"
          },
          {
            "name": "asmjit query varsized in list filter: compilation",
            "value": 4.381,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=1.71 irGeneration=0.665 irPasses.exceptionRegionPreparation=0.0182 asmjit.compile=1.85 backend=0.0378 other=0.111"
          },
          {
            "name": "asmjit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested json scan: compilation",
            "value": 3.889,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.3 irGeneration=0.59 irPasses.exceptionRegionPreparation=0.0182 asmjit.compile=1.81 backend=0.0464 other=0.113"
          },
          {
            "name": "asmjit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query widest schema scan: compilation",
            "value": 11471.958,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=9.62e+03 irGeneration=1.35e+03 irPasses.noThrowInference=0.439 irPasses.exceptionRegionPreparation=0.987 asmjit.compile=506 backend=0.0835 other=3.12"
          },
          {
            "name": "asmjit query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "asmjit query tumbling all aggregates: compilation",
            "value": 15.409,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=5.88 irGeneration=2.87 irPasses.noThrowInference=0.0176 irPasses.exceptionRegionPreparation=0.0729 asmjit.compile=6.31 backend=0.0414 other=0.21"
          },
          {
            "name": "asmjit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling median of expression: compilation",
            "value": 11.731,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=4.55 irGeneration=2.15 irPasses.noThrowInference=0.0112 irPasses.exceptionRegionPreparation=0.0674 asmjit.compile=4.65 backend=0.043 other=0.208"
          },
          {
            "name": "asmjit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding group count: compilation",
            "value": 8.29,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=3.58 irGeneration=1.43 irPasses.noThrowInference=0.009 irPasses.exceptionRegionPreparation=0.0236 asmjit.compile=3.04 backend=0.0411 other=0.159"
          },
          {
            "name": "asmjit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query aggregation of union: compilation",
            "value": 6.074,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.19 irGeneration=0.936 irPasses.noThrowInference=0.00877 irPasses.exceptionRegionPreparation=0.0363 asmjit.compile=2.68 backend=0.0454 other=0.184"
          },
          {
            "name": "asmjit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling left outer join: compilation",
            "value": 44.279,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=16.9 irGeneration=7.26 irPasses.noThrowInference=0.0422 irPasses.exceptionRegionPreparation=0.26 asmjit.compile=19.5 backend=0.0486 other=0.449"
          },
          {
            "name": "asmjit query tumbling left outer join: execution",
            "value": 11,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query tumbling full outer join: compilation",
            "value": 43.551,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=16.7 irGeneration=7.04 irPasses.noThrowInference=0.039 irPasses.exceptionRegionPreparation=0.258 asmjit.compile=19 backend=0.0437 other=0.449"
          },
          {
            "name": "asmjit query tumbling full outer join: execution",
            "value": 12,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding right outer join: compilation",
            "value": 44.302,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17.1 irGeneration=7.09 irPasses.noThrowInference=0.0391 irPasses.exceptionRegionPreparation=0.263 asmjit.compile=19.3 backend=0.0446 other=0.435"
          },
          {
            "name": "asmjit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query sliding inner join: compilation",
            "value": 34.721,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=12.6 irGeneration=4.56 irPasses.noThrowInference=0.0334 irPasses.exceptionRegionPreparation=0.197 asmjit.compile=16.5 backend=0.0462 other=0.36"
          },
          {
            "name": "asmjit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query nested join quoted identifiers: compilation",
            "value": 33.254,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=12.5 irGeneration=4.23 irPasses.noThrowInference=0.0353 irPasses.exceptionRegionPreparation=0.188 asmjit.compile=16 backend=0.0447 other=0.367"
          },
          {
            "name": "asmjit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "asmjit query medical cast filter: compilation",
            "value": 51.589,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=26.2 irGeneration=7.67 irPasses.noThrowInference=0.0189 irPasses.exceptionRegionPreparation=0.0714 asmjit.compile=17.2 backend=0.05 other=0.283"
          },
          {
            "name": "asmjit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark scan: compilation",
            "value": 4.324,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=2.34 irGeneration=1.12 irPasses.noThrowInference=0.00665 irPasses.exceptionRegionPreparation=0.0219 backend=0.72 other=0.126"
          },
          {
            "name": "bc query nexmark scan: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q1 map: compilation",
            "value": 2.267,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.36 irGeneration=0.41 irPasses.exceptionRegionPreparation=0.0166 backend=0.387 other=0.0958"
          },
          {
            "name": "bc query nexmark q1 map: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: compilation",
            "value": 24.53,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=14 irGeneration=5.85 irPasses.noThrowInference=0.0328 irPasses.exceptionRegionPreparation=0.168 backend=4.2 other=0.373"
          },
          {
            "name": "bc query nexmark q5 sliding aggregation join: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join: compilation",
            "value": 48.822,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=29.1 irGeneration=12.1 irPasses.noThrowInference=0.0544 irPasses.exceptionRegionPreparation=0.296 backend=6.63 other=0.485"
          },
          {
            "name": "bc query nexmark q8 tumbling join: execution",
            "value": 24,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: compilation",
            "value": 43.361,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=25.8 irGeneration=10.6 irPasses.noThrowInference=0.0567 irPasses.exceptionRegionPreparation=0.28 backend=6.19 other=0.455"
          },
          {
            "name": "bc query nexmark q8 tumbling join varsized: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query lrb sliding group count: compilation",
            "value": 12.579,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=8.49 irGeneration=2.23 irPasses.noThrowInference=0.0134 irPasses.exceptionRegionPreparation=0.033 backend=1.59 other=0.167"
          },
          {
            "name": "bc query lrb sliding group count: execution",
            "value": 158,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: compilation",
            "value": 13.85,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=8.8 irGeneration=2.77 irPasses.noThrowInference=0.017 irPasses.exceptionRegionPreparation=0.044 backend=2.09 other=0.183"
          },
          {
            "name": "bc query manufacturing sliding multi aggregate: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query debs union: compilation",
            "value": 4.368,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=2.51 irGeneration=0.89 irPasses.noThrowInference=0.00747 irPasses.exceptionRegionPreparation=0.0335 backend=0.81 other=0.156"
          },
          {
            "name": "bc query debs union: execution",
            "value": 12,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query wide arithmetic expression: compilation",
            "value": 2.657,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.51 irGeneration=0.537 irPasses.exceptionRegionPreparation=0.0194 backend=0.425 other=0.111"
          },
          {
            "name": "bc query nested maps: compilation",
            "value": 3.173,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=1.96 irGeneration=0.592 irPasses.exceptionRegionPreparation=0.0165 backend=0.515 other=0.112"
          },
          {
            "name": "bc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query round all integer widths: compilation",
            "value": 6.627,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=4.45 irGeneration=1.19 irPasses.noThrowInference=0.00689 irPasses.exceptionRegionPreparation=0.027 backend=0.87 other=0.134"
          },
          {
            "name": "bc query string concat: compilation",
            "value": 4.586,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=2.67 irGeneration=1.03 irPasses.noThrowInference=0.00622 irPasses.exceptionRegionPreparation=0.0252 backend=0.678 other=0.132"
          },
          {
            "name": "bc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested json scan: compilation",
            "value": 2.426,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.24 irGeneration=0.573 irPasses.exceptionRegionPreparation=0.0184 backend=0.451 other=0.105"
          },
          {
            "name": "bc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding group count: compilation",
            "value": 6.767,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=3.95 irGeneration=1.5 irPasses.noThrowInference=0.00963 irPasses.exceptionRegionPreparation=0.0288 backend=1.07 other=0.162"
          },
          {
            "name": "bc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "bc query aggregation of union: compilation",
            "value": 4.388,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.25 irGeneration=0.997 irPasses.noThrowInference=0.00827 irPasses.exceptionRegionPreparation=0.035 backend=0.854 other=0.171"
          },
          {
            "name": "bc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling left outer join: compilation",
            "value": 33.145,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=18.3 irGeneration=8.4 irPasses.noThrowInference=0.0475 irPasses.exceptionRegionPreparation=0.276 backend=5.53 other=0.459"
          },
          {
            "name": "bc query tumbling left outer join: execution",
            "value": 60,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query tumbling full outer join: compilation",
            "value": 32.608,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=18.2 irGeneration=8.24 irPasses.noThrowInference=0.0421 irPasses.exceptionRegionPreparation=0.274 backend=5.38 other=0.414"
          },
          {
            "name": "bc query tumbling full outer join: execution",
            "value": 70,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding right outer join: compilation",
            "value": 31.822,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17.8 irGeneration=7.99 irPasses.noThrowInference=0.0433 irPasses.exceptionRegionPreparation=0.266 backend=5.32 other=0.411"
          },
          {
            "name": "bc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query sliding inner join: compilation",
            "value": 23.186,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=13.6 irGeneration=5.01 irPasses.noThrowInference=0.0383 irPasses.exceptionRegionPreparation=0.196 backend=4.01 other=0.347"
          },
          {
            "name": "bc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "bc query nested join quoted identifiers: compilation",
            "value": 22.256,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=13.3 irGeneration=4.54 irPasses.noThrowInference=0.0345 irPasses.exceptionRegionPreparation=0.199 backend=3.89 other=0.328"
          },
          {
            "name": "bc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark scan: compilation",
            "value": 4.585,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=2.46 irGeneration=1.09 irPasses.noThrowInference=0.00581 irPasses.exceptionRegionPreparation=0.0213 backend=0.859 other=0.12"
          },
          {
            "name": "tbc query nexmark scan: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q1 map: compilation",
            "value": 2.3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.31 irGeneration=0.4 irPasses.exceptionRegionPreparation=0.0163 backend=0.472 other=0.0953"
          },
          {
            "name": "tbc query nexmark q1 map: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q2 filter: compilation",
            "value": 5.293,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=2.92 irGeneration=1.29 irPasses.noThrowInference=0.00716 irPasses.exceptionRegionPreparation=0.023 backend=0.899 other=0.134"
          },
          {
            "name": "tbc query nexmark q2 filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: compilation",
            "value": 25.111,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=13.9 irGeneration=5.62 irPasses.noThrowInference=0.031 irPasses.exceptionRegionPreparation=0.182 backend=4.93 other=0.358"
          },
          {
            "name": "tbc query nexmark q5 sliding aggregation join: execution",
            "value": 15,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: compilation",
            "value": 49.909,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=29.1 irGeneration=11.8 irPasses.noThrowInference=0.0504 irPasses.exceptionRegionPreparation=0.283 backend=8.13 other=0.506"
          },
          {
            "name": "tbc query nexmark q8 tumbling join: execution",
            "value": 16,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: compilation",
            "value": 44.476,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=25.8 irGeneration=10.6 irPasses.noThrowInference=0.0562 irPasses.exceptionRegionPreparation=0.29 backend=7.38 other=0.514"
          },
          {
            "name": "tbc query nexmark q8 tumbling join varsized: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb filter group sum: compilation",
            "value": 9.74,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=6.31 irGeneration=1.64 irPasses.noThrowInference=0.0117 irPasses.exceptionRegionPreparation=0.0301 backend=1.53 other=0.172"
          },
          {
            "name": "tbc query ysb filter group sum: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query ysb varsized filter group count: compilation",
            "value": 10.272,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=6.43 irGeneration=2.16 irPasses.noThrowInference=0.0106 irPasses.exceptionRegionPreparation=0.0262 backend=1.5 other=0.171"
          },
          {
            "name": "tbc query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group avg: compilation",
            "value": 13.804,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.76 irGeneration=2.64 irPasses.noThrowInference=0.0143 irPasses.exceptionRegionPreparation=0.038 backend=2.17 other=0.183"
          },
          {
            "name": "tbc query lrb sliding group avg: execution",
            "value": 149,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query lrb sliding group count: compilation",
            "value": 12.449,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=8.24 irGeneration=2.17 irPasses.noThrowInference=0.0122 irPasses.exceptionRegionPreparation=0.0331 backend=1.95 other=0.167"
          },
          {
            "name": "tbc query lrb sliding group count: execution",
            "value": 91,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: compilation",
            "value": 9.739,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=6.51 irGeneration=1.52 irPasses.noThrowInference=0.0103 irPasses.exceptionRegionPreparation=0.0278 backend=1.56 other=0.158"
          },
          {
            "name": "tbc query cluster monitoring sliding group sum: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: compilation",
            "value": 14.677,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=8.99 irGeneration=2.76 irPasses.noThrowInference=0.0169 irPasses.exceptionRegionPreparation=0.0436 backend=2.61 other=0.196"
          },
          {
            "name": "tbc query manufacturing sliding multi aggregate: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs range filter: compilation",
            "value": 5.26,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=2.89 irGeneration=1.28 irPasses.noThrowInference=0.00679 irPasses.exceptionRegionPreparation=0.024 backend=0.913 other=0.129"
          },
          {
            "name": "tbc query debs range filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query debs union: compilation",
            "value": 4.653,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=2.55 irGeneration=0.859 irPasses.noThrowInference=0.00747 irPasses.exceptionRegionPreparation=0.0333 backend=0.997 other=0.163"
          },
          {
            "name": "tbc query debs union: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query wide arithmetic expression: compilation",
            "value": 2.654,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.49 irGeneration=0.526 irPasses.exceptionRegionPreparation=0.0192 backend=0.501 other=0.1"
          },
          {
            "name": "tbc query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested maps: compilation",
            "value": 3.378,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2.03 irGeneration=0.598 irPasses.exceptionRegionPreparation=0.0175 backend=0.604 other=0.109"
          },
          {
            "name": "tbc query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query round all integer widths: compilation",
            "value": 6.831,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=4.45 irGeneration=1.16 irPasses.noThrowInference=0.00668 irPasses.exceptionRegionPreparation=0.027 backend=1.01 other=0.128"
          },
          {
            "name": "tbc query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query string concat: compilation",
            "value": 4.622,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=2.64 irGeneration=1.01 irPasses.noThrowInference=0.00547 irPasses.exceptionRegionPreparation=0.0243 backend=0.819 other=0.121"
          },
          {
            "name": "tbc query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query filter on string concat: compilation",
            "value": 3.992,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.19 irGeneration=0.95 irPasses.noThrowInference=0.00522 irPasses.exceptionRegionPreparation=0.0183 backend=0.711 other=0.121"
          },
          {
            "name": "tbc query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query varsized in list filter: compilation",
            "value": 3.082,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=1.72 irGeneration=0.672 irPasses.exceptionRegionPreparation=0.0186 backend=0.601 other=0.115"
          },
          {
            "name": "tbc query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested json scan: compilation",
            "value": 2.581,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.31 irGeneration=0.59 irPasses.exceptionRegionPreparation=0.0184 backend=0.535 other=0.114"
          },
          {
            "name": "tbc query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc query widest schema scan: compilation",
            "value": 11100.786,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=9.71e+03 irGeneration=1.36e+03 irPasses.noThrowInference=0.474 irPasses.exceptionRegionPreparation=1.18 backend=33.2 other=3.1"
          },
          {
            "name": "tbc query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc query tumbling all aggregates: compilation",
            "value": 11.332,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=6.19 irGeneration=2.92 irPasses.noThrowInference=0.0174 irPasses.exceptionRegionPreparation=0.0772 backend=2.03 other=0.207"
          },
          {
            "name": "tbc query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling median of expression: compilation",
            "value": 8.931,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=4.75 irGeneration=2.27 irPasses.noThrowInference=0.0124 irPasses.exceptionRegionPreparation=0.0709 backend=1.61 other=0.198"
          },
          {
            "name": "tbc query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding group count: compilation",
            "value": 6.741,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=3.85 irGeneration=1.48 irPasses.noThrowInference=0.00916 irPasses.exceptionRegionPreparation=0.0235 backend=1.27 other=0.162"
          },
          {
            "name": "tbc query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc query aggregation of union: compilation",
            "value": 4.602,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.3 irGeneration=1.04 irPasses.noThrowInference=0.00848 irPasses.exceptionRegionPreparation=0.0359 backend=1.03 other=0.181"
          },
          {
            "name": "tbc query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling left outer join: compilation",
            "value": 34.017,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=18.4 irGeneration=8.26 irPasses.noThrowInference=0.0475 irPasses.exceptionRegionPreparation=0.289 backend=6.5 other=0.419"
          },
          {
            "name": "tbc query tumbling left outer join: execution",
            "value": 42,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query tumbling full outer join: compilation",
            "value": 33.174,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=18 irGeneration=8.07 irPasses.noThrowInference=0.0434 irPasses.exceptionRegionPreparation=0.266 backend=6.46 other=0.416"
          },
          {
            "name": "tbc query tumbling full outer join: execution",
            "value": 47,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding right outer join: compilation",
            "value": 33.774,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=18.1 irGeneration=8.28 irPasses.noThrowInference=0.0435 irPasses.exceptionRegionPreparation=0.279 backend=6.45 other=0.4"
          },
          {
            "name": "tbc query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query sliding inner join: compilation",
            "value": 24.593,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=14.2 irGeneration=4.89 irPasses.noThrowInference=0.0349 irPasses.exceptionRegionPreparation=0.188 backend=4.83 other=0.329"
          },
          {
            "name": "tbc query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query nested join quoted identifiers: compilation",
            "value": 23.529,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=13.6 irGeneration=4.61 irPasses.noThrowInference=0.0318 irPasses.exceptionRegionPreparation=0.197 backend=4.78 other=0.348"
          },
          {
            "name": "tbc query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc query medical cast filter: compilation",
            "value": 38.019,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=26.6 irGeneration=7.64 irPasses.noThrowInference=0.0183 irPasses.exceptionRegionPreparation=0.0822 backend=3.4 other=0.27"
          },
          {
            "name": "tbc query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark scan: compilation",
            "value": 4.899,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=2.51 irGeneration=1.07 irPasses.noThrowInference=0.00589 irPasses.exceptionRegionPreparation=0.0228 backend=1.15 other=0.132"
          },
          {
            "name": "tbc-jit query nexmark scan: execution",
            "value": 5,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q1 map: compilation",
            "value": 2.651,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.38 irGeneration=0.417 irPasses.exceptionRegionPreparation=0.0167 backend=0.743 other=0.0988"
          },
          {
            "name": "tbc-jit query nexmark q1 map: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: compilation",
            "value": 5.52,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=2.93 irGeneration=1.25 irPasses.noThrowInference=0.00669 irPasses.exceptionRegionPreparation=0.0224 backend=1.18 other=0.141"
          },
          {
            "name": "tbc-jit query nexmark q2 filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: compilation",
            "value": 25.838,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=14.1 irGeneration=5.73 irPasses.noThrowInference=0.0318 irPasses.exceptionRegionPreparation=0.176 backend=5.5 other=0.371"
          },
          {
            "name": "tbc-jit query nexmark q5 sliding aggregation join: execution",
            "value": 13,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: compilation",
            "value": 50.625,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=28.6 irGeneration=12.1 irPasses.noThrowInference=0.0523 irPasses.exceptionRegionPreparation=0.286 backend=9.16 other=0.47"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join: execution",
            "value": 14,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: compilation",
            "value": 44.89,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=25.5 irGeneration=10.4 irPasses.noThrowInference=0.0502 irPasses.exceptionRegionPreparation=0.277 backend=8.26 other=0.422"
          },
          {
            "name": "tbc-jit query nexmark q8 tumbling join varsized: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb filter group sum: compilation",
            "value": 9.966,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=6.26 irGeneration=1.59 irPasses.noThrowInference=0.013 irPasses.exceptionRegionPreparation=0.0281 backend=1.87 other=0.165"
          },
          {
            "name": "tbc-jit query ysb filter group sum: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: compilation",
            "value": 10.169,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=6.18 irGeneration=2.04 irPasses.noThrowInference=0.00985 irPasses.exceptionRegionPreparation=0.0265 backend=1.76 other=0.184"
          },
          {
            "name": "tbc-jit query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: compilation",
            "value": 13.913,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.48 irGeneration=2.64 irPasses.noThrowInference=0.0135 irPasses.exceptionRegionPreparation=0.0383 backend=2.57 other=0.18"
          },
          {
            "name": "tbc-jit query lrb sliding group avg: execution",
            "value": 116,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query lrb sliding group count: compilation",
            "value": 13.102,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=8.4 irGeneration=2.14 irPasses.noThrowInference=0.0142 irPasses.exceptionRegionPreparation=0.0349 backend=2.33 other=0.174"
          },
          {
            "name": "tbc-jit query lrb sliding group count: execution",
            "value": 68,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: compilation",
            "value": 10.596,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=6.66 irGeneration=1.63 irPasses.noThrowInference=0.0122 irPasses.exceptionRegionPreparation=0.028 backend=2.01 other=0.163"
          },
          {
            "name": "tbc-jit query cluster monitoring sliding group sum: execution",
            "value": 4,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: compilation",
            "value": 14.529,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=8.7 irGeneration=2.71 irPasses.noThrowInference=0.019 irPasses.exceptionRegionPreparation=0.0454 backend=2.95 other=0.187"
          },
          {
            "name": "tbc-jit query manufacturing sliding multi aggregate: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs range filter: compilation",
            "value": 5.472,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=2.92 irGeneration=1.2 irPasses.noThrowInference=0.00568 irPasses.exceptionRegionPreparation=0.0236 backend=1.17 other=0.128"
          },
          {
            "name": "tbc-jit query debs range filter: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query debs union: compilation",
            "value": 4.746,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=2.51 irGeneration=0.827 irPasses.noThrowInference=0.00713 irPasses.exceptionRegionPreparation=0.0339 backend=1.25 other=0.148"
          },
          {
            "name": "tbc-jit query debs union: execution",
            "value": 7,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: compilation",
            "value": 3.006,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.5 irGeneration=0.532 irPasses.exceptionRegionPreparation=0.0188 backend=0.761 other=0.106"
          },
          {
            "name": "tbc-jit query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested maps: compilation",
            "value": 3.539,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=2 irGeneration=0.583 irPasses.exceptionRegionPreparation=0.0165 backend=0.83 other=0.112"
          },
          {
            "name": "tbc-jit query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query round all integer widths: compilation",
            "value": 7.324,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=4.65 irGeneration=1.19 irPasses.noThrowInference=0.00638 irPasses.exceptionRegionPreparation=0.0271 backend=1.35 other=0.133"
          },
          {
            "name": "tbc-jit query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query string concat: compilation",
            "value": 4.72,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=2.56 irGeneration=0.945 irPasses.noThrowInference=0.00564 irPasses.exceptionRegionPreparation=0.0241 backend=1.06 other=0.127"
          },
          {
            "name": "tbc-jit query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query filter on string concat: compilation",
            "value": 4.199,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.16 irGeneration=0.952 irPasses.exceptionRegionPreparation=0.0172 backend=0.945 other=0.118"
          },
          {
            "name": "tbc-jit query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query varsized in list filter: compilation",
            "value": 3.299,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=1.69 irGeneration=0.657 irPasses.exceptionRegionPreparation=0.0185 backend=0.813 other=0.113"
          },
          {
            "name": "tbc-jit query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested json scan: compilation",
            "value": 2.823,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.3 irGeneration=0.59 irPasses.exceptionRegionPreparation=0.0177 backend=0.784 other=0.11"
          },
          {
            "name": "tbc-jit query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query widest schema scan: compilation",
            "value": 11052.004,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=9.65e+03 irGeneration=1.36e+03 irPasses.noThrowInference=0.509 irPasses.exceptionRegionPreparation=1.13 backend=42.1 other=2.94"
          },
          {
            "name": "tbc-jit query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: compilation",
            "value": 11.729,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=6.07 irGeneration=2.9 irPasses.noThrowInference=0.015 irPasses.exceptionRegionPreparation=0.0747 backend=2.49 other=0.197"
          },
          {
            "name": "tbc-jit query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling median of expression: compilation",
            "value": 9.155,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=4.65 irGeneration=2.27 irPasses.noThrowInference=0.0134 irPasses.exceptionRegionPreparation=0.0667 backend=1.92 other=0.211"
          },
          {
            "name": "tbc-jit query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding group count: compilation",
            "value": 7.074,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=3.84 irGeneration=1.43 irPasses.noThrowInference=0.00871 irPasses.exceptionRegionPreparation=0.0239 backend=1.61 other=0.154"
          },
          {
            "name": "tbc-jit query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query aggregation of union: compilation",
            "value": 4.883,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.26 irGeneration=1.04 irPasses.noThrowInference=0.00875 irPasses.exceptionRegionPreparation=0.0373 backend=1.34 other=0.187"
          },
          {
            "name": "tbc-jit query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling left outer join: compilation",
            "value": 34.301,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=18.1 irGeneration=8.33 irPasses.noThrowInference=0.0435 irPasses.exceptionRegionPreparation=0.278 backend=7.09 other=0.424"
          },
          {
            "name": "tbc-jit query tumbling left outer join: execution",
            "value": 36,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query tumbling full outer join: compilation",
            "value": 34.031,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=18 irGeneration=7.96 irPasses.noThrowInference=0.0433 irPasses.exceptionRegionPreparation=0.271 backend=7.13 other=0.41"
          },
          {
            "name": "tbc-jit query tumbling full outer join: execution",
            "value": 40,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding right outer join: compilation",
            "value": 33.913,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17.9 irGeneration=8.22 irPasses.noThrowInference=0.0441 irPasses.exceptionRegionPreparation=0.267 backend=7.05 other=0.426"
          },
          {
            "name": "tbc-jit query sliding right outer join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query sliding inner join: compilation",
            "value": 24.775,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=13.7 irGeneration=5.01 irPasses.noThrowInference=0.0368 irPasses.exceptionRegionPreparation=0.193 backend=5.49 other=0.321"
          },
          {
            "name": "tbc-jit query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: compilation",
            "value": 24.76,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=13.8 irGeneration=4.85 irPasses.noThrowInference=0.0391 irPasses.exceptionRegionPreparation=0.206 backend=5.56 other=0.344"
          },
          {
            "name": "tbc-jit query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "tbc-jit query medical cast filter: compilation",
            "value": 39.039,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=26.4 irGeneration=8.17 irPasses.noThrowInference=0.0216 irPasses.exceptionRegionPreparation=0.0766 backend=4.08 other=0.333"
          },
          {
            "name": "tbc-jit query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark scan: compilation",
            "value": 145.784,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds\npasses tracing=2.49 irGeneration=1.1 irPasses.noThrowInference=0.0057 irPasses.exceptionRegionPreparation=0.0221 cpp.loweringFromIR=0.933 cpp.compile=141 other=0.153"
          },
          {
            "name": "cpp query nexmark scan: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q1 map: compilation",
            "value": 106.615,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds\npasses tracing=1.33 irGeneration=0.404 irPasses.exceptionRegionPreparation=0.0173 cpp.loweringFromIR=0.509 cpp.compile=104 other=0.155"
          },
          {
            "name": "cpp query nexmark q1 map: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q2 filter: compilation",
            "value": 153.608,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds\npasses tracing=2.93 irGeneration=1.2 irPasses.noThrowInference=0.00578 irPasses.exceptionRegionPreparation=0.0227 cpp.loweringFromIR=1.01 cpp.compile=148 other=0.203"
          },
          {
            "name": "cpp query nexmark q2 filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: compilation",
            "value": 730.067,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds\npasses tracing=13.9 irGeneration=5.78 irPasses.noThrowInference=0.0337 irPasses.exceptionRegionPreparation=0.183 cpp.loweringFromIR=4.62 cpp.compile=704 backend=0.0212 other=0.578"
          },
          {
            "name": "cpp query nexmark q5 sliding aggregation join: execution",
            "value": 8,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 6 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: compilation",
            "value": 902.346,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds\npasses tracing=27.5 irGeneration=11.8 irPasses.noThrowInference=0.0516 irPasses.exceptionRegionPreparation=0.293 cpp.loweringFromIR=8.03 cpp.compile=854 backend=0.0113 other=0.615"
          },
          {
            "name": "cpp query nexmark q8 tumbling join: execution",
            "value": 6,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: compilation",
            "value": 878.901,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds\npasses tracing=25.1 irGeneration=10.5 irPasses.noThrowInference=0.0513 irPasses.exceptionRegionPreparation=0.28 cpp.loweringFromIR=7.44 cpp.compile=835 backend=0.0108 other=0.607"
          },
          {
            "name": "cpp query nexmark q8 tumbling join varsized: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb filter group sum: compilation",
            "value": 235.413,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=6.17 irGeneration=1.61 irPasses.noThrowInference=0.0104 irPasses.exceptionRegionPreparation=0.0298 cpp.loweringFromIR=1.55 cpp.compile=226 backend=0.00712 other=0.211"
          },
          {
            "name": "cpp query ysb filter group sum: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query ysb varsized filter group count: compilation",
            "value": 237.84,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds\npasses tracing=6.7 irGeneration=2.13 irPasses.noThrowInference=0.011 irPasses.exceptionRegionPreparation=0.0283 cpp.loweringFromIR=1.5 cpp.compile=228 backend=0.00706 other=0.236"
          },
          {
            "name": "cpp query ysb varsized filter group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group avg: compilation",
            "value": 296.826,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds\npasses tracing=8.79 irGeneration=2.75 irPasses.noThrowInference=0.0142 irPasses.exceptionRegionPreparation=0.0394 cpp.loweringFromIR=2.21 cpp.compile=282 backend=0.00721 other=0.242"
          },
          {
            "name": "cpp query lrb sliding group avg: execution",
            "value": 67,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query lrb sliding group count: compilation",
            "value": 260.795,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds\npasses tracing=8.22 irGeneration=2.06 irPasses.noThrowInference=0.0116 irPasses.exceptionRegionPreparation=0.0331 cpp.loweringFromIR=1.93 cpp.compile=248 backend=0.00694 other=0.208"
          },
          {
            "name": "cpp query lrb sliding group count: execution",
            "value": 30,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: compilation",
            "value": 239.549,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds\npasses tracing=6.65 irGeneration=1.59 irPasses.noThrowInference=0.0106 irPasses.exceptionRegionPreparation=0.0313 cpp.loweringFromIR=1.64 cpp.compile=229 backend=0.00703 other=0.251"
          },
          {
            "name": "cpp query cluster monitoring sliding group sum: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: compilation",
            "value": 323.246,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds\npasses tracing=8.67 irGeneration=2.68 irPasses.noThrowInference=0.0149 irPasses.exceptionRegionPreparation=0.0452 cpp.loweringFromIR=2.47 cpp.compile=310 backend=0.0073 other=0.236"
          },
          {
            "name": "cpp query manufacturing sliding multi aggregate: execution",
            "value": 2,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs range filter: compilation",
            "value": 139.063,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds\npasses tracing=2.83 irGeneration=1.24 irPasses.noThrowInference=0.00618 irPasses.exceptionRegionPreparation=0.0241 cpp.loweringFromIR=0.954 cpp.compile=134 other=0.197"
          },
          {
            "name": "cpp query debs range filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query debs union: compilation",
            "value": 273.84,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds\npasses tracing=2.59 irGeneration=0.884 irPasses.noThrowInference=0.00862 irPasses.exceptionRegionPreparation=0.0375 cpp.loweringFromIR=1.05 cpp.compile=269 backend=0.0111 other=0.287"
          },
          {
            "name": "cpp query debs union: execution",
            "value": 3,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query wide arithmetic expression: compilation",
            "value": 109.576,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds\npasses tracing=1.6 irGeneration=0.556 irPasses.exceptionRegionPreparation=0.0194 cpp.loweringFromIR=0.534 cpp.compile=107 other=0.123"
          },
          {
            "name": "cpp query wide arithmetic expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested maps: compilation",
            "value": 119.891,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds\npasses tracing=1.91 irGeneration=0.581 irPasses.exceptionRegionPreparation=0.0174 cpp.loweringFromIR=0.698 cpp.compile=117 other=0.159"
          },
          {
            "name": "cpp query nested maps: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query round all integer widths: compilation",
            "value": 169.055,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds\npasses tracing=4.57 irGeneration=1.19 irPasses.noThrowInference=0.00623 irPasses.exceptionRegionPreparation=0.0266 cpp.loweringFromIR=1.13 cpp.compile=162 other=0.228"
          },
          {
            "name": "cpp query round all integer widths: execution",
            "value": 1,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query string concat: compilation",
            "value": 140.639,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds\npasses tracing=2.52 irGeneration=0.957 irPasses.noThrowInference=0.00525 irPasses.exceptionRegionPreparation=0.0245 cpp.loweringFromIR=0.865 cpp.compile=136 other=0.152"
          },
          {
            "name": "cpp query string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query filter on string concat: compilation",
            "value": 115.094,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds\npasses tracing=2.15 irGeneration=0.924 irPasses.noThrowInference=0.0051 irPasses.exceptionRegionPreparation=0.0172 cpp.loweringFromIR=0.772 cpp.compile=111 other=0.139"
          },
          {
            "name": "cpp query filter on string concat: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query varsized in list filter: compilation",
            "value": 112.112,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds\npasses tracing=1.8 irGeneration=0.675 irPasses.exceptionRegionPreparation=0.018 cpp.loweringFromIR=0.614 cpp.compile=109 other=0.163"
          },
          {
            "name": "cpp query varsized in list filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested json scan: compilation",
            "value": 114.587,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds\npasses tracing=1.27 irGeneration=0.595 irPasses.exceptionRegionPreparation=0.0178 cpp.loweringFromIR=0.555 cpp.compile=112 other=0.136"
          },
          {
            "name": "cpp query nested json scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 1 pipelines, 5 rounds"
          },
          {
            "name": "cpp query widest schema scan: compilation",
            "value": 14914.387,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds\npasses tracing=9.56e+03 irGeneration=1.34e+03 irPasses.noThrowInference=0.553 irPasses.exceptionRegionPreparation=1.19 cpp.loweringFromIR=33.9 cpp.compile=3.97e+03 backend=0.00732 other=3.64"
          },
          {
            "name": "cpp query widest schema scan: execution",
            "value": 1,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 1 pipelines, 2 rounds"
          },
          {
            "name": "cpp query tumbling all aggregates: compilation",
            "value": 304.675,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds\npasses tracing=5.89 irGeneration=2.91 irPasses.noThrowInference=0.015 irPasses.exceptionRegionPreparation=0.0745 cpp.loweringFromIR=2.13 cpp.compile=294 backend=0.00738 other=0.257"
          },
          {
            "name": "cpp query tumbling all aggregates: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling median of expression: compilation",
            "value": 264.647,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds\npasses tracing=4.5 irGeneration=2.2 irPasses.noThrowInference=0.0124 irPasses.exceptionRegionPreparation=0.0668 cpp.loweringFromIR=1.53 cpp.compile=256 backend=0.00698 other=0.255"
          },
          {
            "name": "cpp query tumbling median of expression: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding group count: compilation",
            "value": 213.103,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds\npasses tracing=3.74 irGeneration=1.42 irPasses.noThrowInference=0.00841 irPasses.exceptionRegionPreparation=0.0246 cpp.loweringFromIR=1.3 cpp.compile=206 backend=0.00706 other=0.196"
          },
          {
            "name": "cpp query sliding group count: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 2 pipelines, 5 rounds"
          },
          {
            "name": "cpp query aggregation of union: compilation",
            "value": 336.441,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds\npasses tracing=2.36 irGeneration=1.11 irPasses.noThrowInference=0.0106 irPasses.exceptionRegionPreparation=0.0418 cpp.loweringFromIR=1.08 cpp.compile=332 backend=0.0138 other=0.277"
          },
          {
            "name": "cpp query aggregation of union: execution",
            "value": 1,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling left outer join: compilation",
            "value": 797.355,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17.5 irGeneration=8.27 irPasses.noThrowInference=0.0462 irPasses.exceptionRegionPreparation=0.288 cpp.loweringFromIR=6.44 cpp.compile=763 backend=0.0112 other=0.584"
          },
          {
            "name": "cpp query tumbling left outer join: execution",
            "value": 14,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query tumbling full outer join: compilation",
            "value": 786.813,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17.4 irGeneration=8.26 irPasses.noThrowInference=0.0413 irPasses.exceptionRegionPreparation=0.267 cpp.loweringFromIR=6.44 cpp.compile=753 backend=0.0108 other=0.587"
          },
          {
            "name": "cpp query tumbling full outer join: execution",
            "value": 15,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding right outer join: compilation",
            "value": 781.483,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds\npasses tracing=17.4 irGeneration=7.97 irPasses.noThrowInference=0.0447 irPasses.exceptionRegionPreparation=0.268 cpp.loweringFromIR=6.3 cpp.compile=748 backend=0.0102 other=0.565"
          },
          {
            "name": "cpp query sliding right outer join: execution",
            "value": 2,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query sliding inner join: compilation",
            "value": 618.163,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds\npasses tracing=13.8 irGeneration=4.93 irPasses.noThrowInference=0.03 irPasses.exceptionRegionPreparation=0.192 cpp.loweringFromIR=4.82 cpp.compile=594 backend=0.0106 other=0.623"
          },
          {
            "name": "cpp query sliding inner join: execution",
            "value": 1,
            "unit": "ms",
            "extra": "guide/guide12:1, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query nested join quoted identifiers: compilation",
            "value": 625.265,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds\npasses tracing=13.3 irGeneration=4.58 irPasses.noThrowInference=0.0297 irPasses.exceptionRegionPreparation=0.203 cpp.loweringFromIR=4.84 cpp.compile=602 backend=0.0105 other=0.53"
          },
          {
            "name": "cpp query nested join quoted identifiers: execution",
            "value": 1,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 3 pipelines, 5 rounds"
          },
          {
            "name": "cpp query medical cast filter: compilation",
            "value": 425.713,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds\npasses tracing=26.8 irGeneration=7.78 irPasses.noThrowInference=0.0246 irPasses.exceptionRegionPreparation=0.075 cpp.loweringFromIR=3.67 cpp.compile=387 other=0.332"
          },
          {
            "name": "cpp query medical cast filter: execution",
            "value": 1,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 1 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: compilation",
            "value": 58.612,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds\npasses tracing=2.42 irGeneration=1.1 irPasses.noThrowInference=0.00505 irPasses.exceptionRegionPreparation=0.0217 asmjit.compile=2.82 mlir.loweringFromIR=2.39 mlir.pipeline=6.62 jit.codegen=28.1 jit.compile=41.7 other=0.612"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark scan: execution",
            "value": 52,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: compilation",
            "value": 35.847,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds\npasses tracing=1.38 irGeneration=0.421 irPasses.exceptionRegionPreparation=0.016 asmjit.compile=1.4 mlir.loweringFromIR=1.52 mlir.pipeline=4.11 jit.codegen=16.5 jit.compile=25.7 other=0.542"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q1 map: execution",
            "value": 31,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:2, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: compilation",
            "value": 62.403,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds\npasses tracing=2.97 irGeneration=1.19 irPasses.noThrowInference=0.00593 irPasses.exceptionRegionPreparation=0.0222 asmjit.compile=2.97 mlir.loweringFromIR=2.54 mlir.pipeline=7.2 jit.codegen=29.2 jit.compile=43.7 other=0.535"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q2 filter: execution",
            "value": 53,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: compilation",
            "value": 811.344,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds\npasses tracing=25.2 irGeneration=9.68 irPasses.noThrowInference=0.0447 irPasses.exceptionRegionPreparation=0.201 asmjit.compile=21.2 mlir.loweringFromIR=24.2 mlir.pipeline=92.8 llvm.optimizerBuild=0.0242 jit.codegen=333 jit.compile=620 other=4.14"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q5 sliding aggregation join: execution",
            "value": 148,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:4, 12 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: compilation",
            "value": 782.094,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds\npasses tracing=32 irGeneration=11.2 irPasses.noThrowInference=0.0525 irPasses.exceptionRegionPreparation=0.303 asmjit.compile=25.8 mlir.loweringFromIR=30.1 mlir.pipeline=95.4 llvm.optimizerBuild=0.0144 jit.codegen=327 jit.compile=580 other=3.93"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join: execution",
            "value": 337,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: compilation",
            "value": 745.775,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds\npasses tracing=28.9 irGeneration=10.6 irPasses.noThrowInference=0.0638 irPasses.exceptionRegionPreparation=0.304 asmjit.compile=25.2 mlir.loweringFromIR=28.3 mlir.pipeline=87 llvm.optimizerBuild=0.017 jit.codegen=315 jit.compile=559 other=3.68"
          },
          {
            "name": "tiered-asmjit-mlir query nexmark q8 tumbling join varsized: execution",
            "value": 316,
            "unit": "ms",
            "extra": "benchmark_small/Nexmark_with_varsized:6, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: compilation",
            "value": 112.098,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=6.2 irGeneration=1.61 irPasses.noThrowInference=0.0127 irPasses.exceptionRegionPreparation=0.0287 asmjit.compile=3.97 mlir.loweringFromIR=4.22 mlir.pipeline=10.3 llvm.optimizerBuild=0.00604 jit.codegen=48.8 jit.compile=83.2 other=0.998"
          },
          {
            "name": "tiered-asmjit-mlir query ysb filter group sum: execution",
            "value": 64,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: compilation",
            "value": 109.115,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds\npasses tracing=6.05 irGeneration=2.12 irPasses.noThrowInference=0.0122 irPasses.exceptionRegionPreparation=0.0274 asmjit.compile=3.8 mlir.loweringFromIR=3.63 mlir.pipeline=10 llvm.optimizerBuild=0.00557 jit.codegen=45.9 jit.compile=79.4 other=1.01"
          },
          {
            "name": "tiered-asmjit-mlir query ysb varsized filter group count: execution",
            "value": 59,
            "unit": "ms",
            "extra": "benchmark_small/YahooStreamingBenchmark_with_varsized:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: compilation",
            "value": 156.921,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds\npasses tracing=8.37 irGeneration=2.7 irPasses.noThrowInference=0.0143 irPasses.exceptionRegionPreparation=0.0387 asmjit.compile=5.69 mlir.loweringFromIR=7.06 mlir.pipeline=18.6 llvm.optimizerBuild=0.00666 jit.codegen=56.5 jit.compile=112 other=1.22"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group avg: execution",
            "value": 93,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: compilation",
            "value": 148.955,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds\npasses tracing=8.22 irGeneration=2.13 irPasses.noThrowInference=0.0138 irPasses.exceptionRegionPreparation=0.0337 asmjit.compile=4.44 mlir.loweringFromIR=6.08 mlir.pipeline=15.8 llvm.optimizerBuild=0.00668 jit.codegen=57.3 jit.compile=109 other=1.15"
          },
          {
            "name": "tiered-asmjit-mlir query lrb sliding group count: execution",
            "value": 87,
            "unit": "ms",
            "extra": "benchmark_small/LinearRoadBenchmark:2, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: compilation",
            "value": 114.749,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds\npasses tracing=6.41 irGeneration=1.61 irPasses.noThrowInference=0.0113 irPasses.exceptionRegionPreparation=0.0276 asmjit.compile=4.16 mlir.loweringFromIR=5.1 mlir.pipeline=10.5 llvm.optimizerBuild=0.00542 jit.codegen=49.1 jit.compile=84.1 other=0.966"
          },
          {
            "name": "tiered-asmjit-mlir query cluster monitoring sliding group sum: execution",
            "value": 64,
            "unit": "ms",
            "extra": "benchmark_small/ClusterMonitoring:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: compilation",
            "value": 160.406,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds\npasses tracing=8.53 irGeneration=2.75 irPasses.noThrowInference=0.0213 irPasses.exceptionRegionPreparation=0.0458 asmjit.compile=7.09 mlir.loweringFromIR=6.72 mlir.pipeline=16.7 llvm.optimizerBuild=0.00592 jit.codegen=70.4 jit.compile=115 other=1.41"
          },
          {
            "name": "tiered-asmjit-mlir query manufacturing sliding multi aggregate: execution",
            "value": 72,
            "unit": "ms",
            "extra": "benchmark_small/Manufacturing:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: compilation",
            "value": 61.247,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds\npasses tracing=2.84 irGeneration=1.2 irPasses.noThrowInference=0.00582 irPasses.exceptionRegionPreparation=0.0243 asmjit.compile=2.85 mlir.loweringFromIR=2.47 mlir.pipeline=6.84 jit.codegen=29.2 jit.compile=43.4 other=0.636"
          },
          {
            "name": "tiered-asmjit-mlir query debs range filter: execution",
            "value": 53,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: compilation",
            "value": 100.459,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds\npasses tracing=2.77 irGeneration=0.823 irPasses.noThrowInference=0.00815 irPasses.exceptionRegionPreparation=0.038 asmjit.compile=2.84 mlir.loweringFromIR=4.11 mlir.pipeline=11.8 llvm.optimizerBuild=0.00859 jit.codegen=45.5 jit.compile=74.7 other=1.27"
          },
          {
            "name": "tiered-asmjit-mlir query debs union: execution",
            "value": 33,
            "unit": "ms",
            "extra": "benchmark_small/DEBS:8, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: compilation",
            "value": 39.606,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds\npasses tracing=1.56 irGeneration=0.527 irPasses.exceptionRegionPreparation=0.0218 asmjit.compile=1.54 mlir.loweringFromIR=1.56 mlir.pipeline=4.08 jit.codegen=18.8 jit.compile=28.6 other=0.514"
          },
          {
            "name": "tiered-asmjit-mlir query wide arithmetic expression: execution",
            "value": 35,
            "unit": "ms",
            "extra": "operator/projection/Filter_Map_Queries:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: compilation",
            "value": 44.447,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds\npasses tracing=1.96 irGeneration=0.614 irPasses.noThrowInference=0.00506 irPasses.exceptionRegionPreparation=0.0174 asmjit.compile=1.93 mlir.loweringFromIR=1.77 mlir.pipeline=4.59 jit.codegen=20.9 jit.compile=32 other=0.544"
          },
          {
            "name": "tiered-asmjit-mlir query nested maps: execution",
            "value": 39,
            "unit": "ms",
            "extra": "operator/map/Map_Add:5, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: compilation",
            "value": 74.097,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds\npasses tracing=4.75 irGeneration=1.26 irPasses.noThrowInference=0.009 irPasses.exceptionRegionPreparation=0.0297 asmjit.compile=3.61 mlir.loweringFromIR=3.06 mlir.pipeline=8.36 jit.codegen=34.3 jit.compile=51.4 other=0.697"
          },
          {
            "name": "tiered-asmjit-mlir query round all integer widths: execution",
            "value": 62,
            "unit": "ms",
            "extra": "function/arithmetical/FunctionRound:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: compilation",
            "value": 54.968,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds\npasses tracing=2.52 irGeneration=0.932 irPasses.noThrowInference=0.00549 irPasses.exceptionRegionPreparation=0.0239 asmjit.compile=2.5 mlir.loweringFromIR=2.14 mlir.pipeline=6.23 jit.codegen=25.3 jit.compile=38.7 other=0.622"
          },
          {
            "name": "tiered-asmjit-mlir query string concat: execution",
            "value": 47,
            "unit": "ms",
            "extra": "operator/selection/SelectionNull:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: compilation",
            "value": 47.63,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds\npasses tracing=2.13 irGeneration=0.919 irPasses.noThrowInference=0.0054 irPasses.exceptionRegionPreparation=0.017 asmjit.compile=2.12 mlir.loweringFromIR=2 mlir.pipeline=5.18 jit.codegen=22 jit.compile=33.4 other=0.591"
          },
          {
            "name": "tiered-asmjit-mlir query filter on string concat: execution",
            "value": 40,
            "unit": "ms",
            "extra": "operator/selection/Selection_NotEquals:7, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: compilation",
            "value": 44.614,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds\npasses tracing=1.69 irGeneration=0.653 irPasses.exceptionRegionPreparation=0.0178 asmjit.compile=1.87 mlir.loweringFromIR=1.72 mlir.pipeline=4.5 jit.codegen=21 jit.compile=32.3 other=0.505"
          },
          {
            "name": "tiered-asmjit-mlir query varsized in list filter: execution",
            "value": 38,
            "unit": "ms",
            "extra": "parser/VarSizedSupport:3, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: compilation",
            "value": 43.278,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds\npasses tracing=1.27 irGeneration=0.578 irPasses.exceptionRegionPreparation=0.0173 asmjit.compile=1.83 mlir.loweringFromIR=1.61 mlir.pipeline=4.45 jit.codegen=21.5 jit.compile=31.7 other=0.44"
          },
          {
            "name": "tiered-asmjit-mlir query nested json scan: execution",
            "value": 37,
            "unit": "ms",
            "extra": "formatter/JSON/NestedJSON:4, 2 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: compilation",
            "value": 13935.764,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds\npasses tracing=9.58e+03 irGeneration=1.35e+03 irPasses.noThrowInference=0.506 irPasses.exceptionRegionPreparation=1.16 asmjit.compile=477 mlir.loweringFromIR=97.1 mlir.pipeline=249 llvm.optimizerBuild=0.00807 jit.codegen=1.68e+03 jit.compile=2.13e+03 other=16.7"
          },
          {
            "name": "tiered-asmjit-mlir query widest schema scan: execution",
            "value": 2505,
            "unit": "ms",
            "extra": "formatter/MaxNumberOfSupportedFields:1, 2 pipelines, 2 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: compilation",
            "value": 157.044,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds\npasses tracing=5.93 irGeneration=2.93 irPasses.noThrowInference=0.0165 irPasses.exceptionRegionPreparation=0.0745 asmjit.compile=6.14 mlir.loweringFromIR=5.74 mlir.pipeline=15.1 llvm.optimizerBuild=0.00675 jit.codegen=72.5 jit.compile=118 other=1.24"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling all aggregates: execution",
            "value": 69,
            "unit": "ms",
            "extra": "operator/aggregation/ColumnNames:1, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: compilation",
            "value": 142.047,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds\npasses tracing=4.52 irGeneration=2.22 irPasses.noThrowInference=0.0122 irPasses.exceptionRegionPreparation=0.0655 asmjit.compile=4.78 mlir.loweringFromIR=4.45 mlir.pipeline=12.4 llvm.optimizerBuild=0.0061 jit.codegen=69.3 jit.compile=111 other=1.18"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling median of expression: execution",
            "value": 64,
            "unit": "ms",
            "extra": "operator/aggregation/ExpressionInsideAggregation:3, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: compilation",
            "value": 96.472,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds\npasses tracing=3.69 irGeneration=1.47 irPasses.noThrowInference=0.00961 irPasses.exceptionRegionPreparation=0.0248 asmjit.compile=3.04 mlir.loweringFromIR=3.35 mlir.pipeline=8.11 llvm.optimizerBuild=0.00599 jit.codegen=43 jit.compile=74 other=1.07"
          },
          {
            "name": "tiered-asmjit-mlir query sliding group count: execution",
            "value": 52,
            "unit": "ms",
            "extra": "operator/aggregation/WindowAggregationCount:6, 4 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: compilation",
            "value": 148.12,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds\npasses tracing=2.7 irGeneration=1.1 irPasses.noThrowInference=0.0101 irPasses.exceptionRegionPreparation=0.0437 asmjit.compile=3.31 mlir.loweringFromIR=4.2 mlir.pipeline=13.5 llvm.optimizerBuild=0.0132 jit.codegen=68.4 jit.compile=117 other=1.65"
          },
          {
            "name": "tiered-asmjit-mlir query aggregation of union: execution",
            "value": 33,
            "unit": "ms",
            "extra": "operator/aggregation/AggregationOfUnion:1, 8 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: compilation",
            "value": 691.09,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=20.4 irGeneration=7.64 irPasses.noThrowInference=0.0505 irPasses.exceptionRegionPreparation=0.296 asmjit.compile=22.6 mlir.loweringFromIR=25.4 mlir.pipeline=82.5 llvm.optimizerBuild=0.0156 jit.codegen=294 jit.compile=527 other=3.3"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling left outer join: execution",
            "value": 291,
            "unit": "ms",
            "extra": "operator/join/LeftOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: compilation",
            "value": 687.685,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=20 irGeneration=7.5 irPasses.noThrowInference=0.0475 irPasses.exceptionRegionPreparation=0.282 asmjit.compile=22.6 mlir.loweringFromIR=25.2 mlir.pipeline=81.6 llvm.optimizerBuild=0.0124 jit.codegen=293 jit.compile=523 other=3.39"
          },
          {
            "name": "tiered-asmjit-mlir query tumbling full outer join: execution",
            "value": 285,
            "unit": "ms",
            "extra": "operator/join/FullOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: compilation",
            "value": 668.841,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds\npasses tracing=20.1 irGeneration=7.39 irPasses.noThrowInference=0.0453 irPasses.exceptionRegionPreparation=0.299 asmjit.compile=22.4 mlir.loweringFromIR=24.8 mlir.pipeline=79 llvm.optimizerBuild=0.0144 jit.codegen=283 jit.compile=506 other=3.1"
          },
          {
            "name": "tiered-asmjit-mlir query sliding right outer join: execution",
            "value": 315,
            "unit": "ms",
            "extra": "operator/join/SlidingWindowRightOuterJoin:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: compilation",
            "value": 488.295,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds\npasses tracing=16 irGeneration=4.83 irPasses.noThrowInference=0.0457 irPasses.exceptionRegionPreparation=0.208 asmjit.compile=18.9 mlir.loweringFromIR=19.7 mlir.pipeline=53.7 llvm.optimizerBuild=0.0124 jit.codegen=212 jit.compile=367 other=2.58"
          },
          {
            "name": "tiered-asmjit-mlir query sliding inner join: execution",
            "value": 153,
            "unit": "ms",
            "extra": "guide/guide12:1, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: compilation",
            "value": 471.909,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds\npasses tracing=15.7 irGeneration=4.63 irPasses.noThrowInference=0.0408 irPasses.exceptionRegionPreparation=0.22 asmjit.compile=19.5 mlir.loweringFromIR=19.3 mlir.pipeline=52.8 llvm.optimizerBuild=0.014 jit.codegen=204 jit.compile=352 other=2.84"
          },
          {
            "name": "tiered-asmjit-mlir query nested join quoted identifiers: execution",
            "value": 152,
            "unit": "ms",
            "extra": "datatype/QuotedIdentifiers:5, 6 pipelines, 5 rounds"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: compilation",
            "value": 180.734,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds\npasses tracing=26.9 irGeneration=7.97 irPasses.noThrowInference=0.0246 irPasses.exceptionRegionPreparation=0.0731 asmjit.compile=16.5 mlir.loweringFromIR=8.54 mlir.pipeline=28 llvm.optimizerBuild=0.00505 jit.codegen=58.5 jit.compile=89.5 other=1.46"
          },
          {
            "name": "tiered-asmjit-mlir query medical cast filter: execution",
            "value": 127,
            "unit": "ms",
            "extra": "medical/MedicalUseCase:1, 2 pipelines, 5 rounds"
          },
          {
            "name": "mlir suite compilation: total",
            "value": 105022.742,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation: median per pipeline",
            "value": 44.35,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: backend.totalMs",
            "value": 86976.245,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: frontend.totalMs",
            "value": 17271.141,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irGeneration.ms",
            "value": 2731.595,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 40.706,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.noThrowInference.ms",
            "value": 9.446,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: irPasses.totalMs",
            "value": 52.525,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.codegen.ms",
            "value": 50741.315,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: jit.compile.ms",
            "value": 73342.989,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: llvm.optimizerBuild.ms",
            "value": 2.846,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.loweringFromIR.ms",
            "value": 2612.568,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: mlir.pipeline.ms",
            "value": 10463.489,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite compilation phase: tracing.ms",
            "value": 14461.034,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite generated code: ir.operations",
            "value": 2600341,
            "unit": "ops",
            "extra": "893 pipelines"
          },
          {
            "name": "mlir suite execution: geometric mean per query",
            "value": 1.444,
            "unit": "ms",
            "extra": "299 queries"
          },
          {
            "name": "mlir suite execution: benchmark_small/ geometric mean",
            "value": 2.217,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "mlir suite execution: bug/ geometric mean",
            "value": 2,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "mlir suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "mlir suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "22 queries"
          },
          {
            "name": "mlir suite execution: function/ geometric mean",
            "value": 1.009,
            "unit": "ms",
            "extra": "77 queries"
          },
          {
            "name": "mlir suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "mlir suite execution: inference/ geometric mean",
            "value": 3.911,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "mlir suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "19 queries"
          },
          {
            "name": "mlir suite execution: operator/ geometric mean",
            "value": 1.206,
            "unit": "ms",
            "extra": "99 queries"
          },
          {
            "name": "mlir suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "9 queries"
          },
          {
            "name": "mlir suite execution: regression/ geometric mean",
            "value": 1.334,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "mlir suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "mlir suite execution: sources/ geometric mean",
            "value": 25.678,
            "unit": "ms",
            "extra": "18 queries"
          },
          {
            "name": "asmjit suite compilation: total",
            "value": 24867.008,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation: median per pipeline",
            "value": 3.701,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: asmjit.compile.ms",
            "value": 6930.13,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: backend.totalMs",
            "value": 6932.142,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: frontend.totalMs",
            "value": 17835.486,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irGeneration.ms",
            "value": 3035.837,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 46.563,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.noThrowInference.ms",
            "value": 10.207,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: irPasses.totalMs",
            "value": 59.301,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite compilation phase: tracing.ms",
            "value": 14711.564,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite generated code: ir.operations",
            "value": 2600341,
            "unit": "ops",
            "extra": "893 pipelines"
          },
          {
            "name": "asmjit suite execution: geometric mean per query",
            "value": 1.886,
            "unit": "ms",
            "extra": "203 queries"
          },
          {
            "name": "asmjit suite execution: benchmark_small/ geometric mean",
            "value": 2.405,
            "unit": "ms",
            "extra": "27 queries"
          },
          {
            "name": "asmjit suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "asmjit suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "asmjit suite execution: formatter/ geometric mean",
            "value": 1.183,
            "unit": "ms",
            "extra": "21 queries"
          },
          {
            "name": "asmjit suite execution: function/ geometric mean",
            "value": 1.192,
            "unit": "ms",
            "extra": "44 queries"
          },
          {
            "name": "asmjit suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "asmjit suite execution: inference/ geometric mean",
            "value": 4.629,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "asmjit suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "12 queries"
          },
          {
            "name": "asmjit suite execution: operator/ geometric mean",
            "value": 1.444,
            "unit": "ms",
            "extra": "60 queries"
          },
          {
            "name": "asmjit suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "asmjit suite execution: regression/ geometric mean",
            "value": 4.351,
            "unit": "ms",
            "extra": "5 queries"
          },
          {
            "name": "asmjit suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "asmjit suite execution: sources/ geometric mean",
            "value": 89.02,
            "unit": "ms",
            "extra": "13 queries"
          },
          {
            "name": "asmjit suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "tbc suite compilation: total",
            "value": 20008.143,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation: median per pipeline",
            "value": 3.241,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation phase: backend.totalMs",
            "value": 1529,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation phase: frontend.totalMs",
            "value": 18380.013,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irGeneration.ms",
            "value": 3229.298,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 46.675,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.noThrowInference.ms",
            "value": 10.664,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation phase: irPasses.totalMs",
            "value": 59.809,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite compilation phase: tracing.ms",
            "value": 15061.126,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite generated code: ir.operations",
            "value": 2600341,
            "unit": "ops",
            "extra": "893 pipelines"
          },
          {
            "name": "tbc suite execution: geometric mean per query",
            "value": 1.886,
            "unit": "ms",
            "extra": "215 queries"
          },
          {
            "name": "tbc suite execution: benchmark_small/ geometric mean",
            "value": 4.355,
            "unit": "ms",
            "extra": "29 queries"
          },
          {
            "name": "tbc suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "tbc suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "tbc suite execution: formatter/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "13 queries"
          },
          {
            "name": "tbc suite execution: function/ geometric mean",
            "value": 1.019,
            "unit": "ms",
            "extra": "36 queries"
          },
          {
            "name": "tbc suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: inference/ geometric mean",
            "value": 4.182,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "tbc suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "23 queries"
          },
          {
            "name": "tbc suite execution: operator/ geometric mean",
            "value": 1.505,
            "unit": "ms",
            "extra": "60 queries"
          },
          {
            "name": "tbc suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "11 queries"
          },
          {
            "name": "tbc suite execution: regression/ geometric mean",
            "value": 1.75,
            "unit": "ms",
            "extra": "8 queries"
          },
          {
            "name": "tbc suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "2 queries"
          },
          {
            "name": "tbc suite execution: sources/ geometric mean",
            "value": 30.887,
            "unit": "ms",
            "extra": "17 queries"
          },
          {
            "name": "cpp suite compilation: total",
            "value": 208903.337,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation: median per pipeline",
            "value": 127.981,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: backend.totalMs",
            "value": 190996.556,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.compile.ms",
            "value": 189859.755,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: cpp.loweringFromIR.ms",
            "value": 1133.425,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: frontend.totalMs",
            "value": 17776.356,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irGeneration.ms",
            "value": 2904.98,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.exceptionRegionPreparation.ms",
            "value": 45.275,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.noThrowInference.ms",
            "value": 10.184,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: irPasses.totalMs",
            "value": 58.212,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite compilation phase: tracing.ms",
            "value": 14783.295,
            "unit": "ms",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite generated code: ir.operations",
            "value": 2600341,
            "unit": "ops",
            "extra": "893 pipelines"
          },
          {
            "name": "cpp suite execution: geometric mean per query",
            "value": 1.58,
            "unit": "ms",
            "extra": "259 queries"
          },
          {
            "name": "cpp suite execution: benchmark_small/ geometric mean",
            "value": 2.728,
            "unit": "ms",
            "extra": "28 queries"
          },
          {
            "name": "cpp suite execution: bug/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          },
          {
            "name": "cpp suite execution: datatype/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "cpp suite execution: formatter/ geometric mean",
            "value": 1.032,
            "unit": "ms",
            "extra": "22 queries"
          },
          {
            "name": "cpp suite execution: function/ geometric mean",
            "value": 1.012,
            "unit": "ms",
            "extra": "58 queries"
          },
          {
            "name": "cpp suite execution: guide/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "6 queries"
          },
          {
            "name": "cpp suite execution: inference/ geometric mean",
            "value": 4.629,
            "unit": "ms",
            "extra": "4 queries"
          },
          {
            "name": "cpp suite execution: medical/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "17 queries"
          },
          {
            "name": "cpp suite execution: operator/ geometric mean",
            "value": 1.268,
            "unit": "ms",
            "extra": "84 queries"
          },
          {
            "name": "cpp suite execution: parser/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "7 queries"
          },
          {
            "name": "cpp suite execution: regression/ geometric mean",
            "value": 1.627,
            "unit": "ms",
            "extra": "9 queries"
          },
          {
            "name": "cpp suite execution: sinks/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "3 queries"
          },
          {
            "name": "cpp suite execution: sources/ geometric mean",
            "value": 38.714,
            "unit": "ms",
            "extra": "16 queries"
          },
          {
            "name": "cpp suite execution: tuples/ geometric mean",
            "value": 1,
            "unit": "ms",
            "extra": "1 queries"
          }
        ]
      }
    ]
  }
}