# Graphs of the IR

Nautilus can draw its intermediate representation (SSA NIR) with [Graphviz](https://graphviz.org) or
[Mermaid](https://mermaid.js.org).

| Option                             | Default  | Description                                                                              |
|------------------------------------|----------|------------------------------------------------------------------------------------------|
| dump.graph=[true,false]            | false    | Writes a graph of the module, as `graphviz.dot` or `mermaid.mermaid`.                    |
| dump.graph.type=[mermaid,graphviz] | graphviz | The format of the graph.                                                                 |
| dump.graph.full=[true,false]       | false    | The control flow only (false), or the instructions and the data flow as well (true).     |

`dump.file` and `dump.console` decide where it goes, as for the other dumps ([engine.md](engine.md#dump-options)).

## Example

A loop that calls a native function and sums up its results:

<!-- example-context
int32_t add(int32_t x, int32_t y);
-->

```cpp
val<int32_t> loopDirectCall(val<int32_t> c, val<int32_t> x) {
    val<int32_t> sum = 0;
    for (val<int32_t> i = 0; i < c; i = i + 1) {
        sum = invoke<>(add, sum, x);
    }
    return sum;
}
```

The IR (`dump.after_nir_conversion`):

```
nir 1.0
pointer #p0 = callee local 0x5621f0d39330
callee #c0 = external #p0 : (i32 sext, i32 sext) -> i32 sext attrs(noUnwind)

func export @execute : (i32 sext, i32 sext) -> i32 sext {
^b0(%0: i32, %1: i32):
  br ^b1(0:i32, 0:i32)
^b1(%3: i32, %4: i32):
  %5 = cmp.lt.s %3, %0
  condbr %5, ^b2, ^b3 prob 2147483647
^b2:
  %7 = call #c0(%4, %1)
  %8 = add %3, 1:i32
  br ^b1(%8, %7)
^b3:
  ret %4
}
```

`^b0` is the entry, `^b1` the head of the loop, `^b2` its body and `^b3` the exit. The values that change in the loop,
`i` and `sum`, are the arguments of `^b1`.

## Control flow

With `dump.graph.full=false` a node is a block and an edge a jump. The edges of a branch are labeled with its side, the
edge to the landing pad of a call that may throw with `unwind`.

```mermaid
flowchart TD
subgraph f0["execute"]
  f0_b0["Block 0"]
  style f0_b0 fill:#e98693,color:#1a1919
  f0_b1["Block 1"]
  style f0_b1 fill:#e98693,color:#1a1919
  f0_b2["Block 2"]
  style f0_b2 fill:#e98693,color:#1a1919
  f0_b3["Block 3"]
  style f0_b3 fill:#e98693,color:#1a1919
end
  f0_b0 --> f0_b1
  linkStyle 0 stroke:#da2d4f,stroke-width:2px
  f0_b1 -- true --> f0_b2
  linkStyle 1 stroke:#da2d4f,stroke-width:2px
  f0_b1 -- false --> f0_b3
  linkStyle 2 stroke:#da2d4f,stroke-width:2px
  f0_b2 --> f0_b1
  linkStyle 3 stroke:#da2d4f,stroke-width:2px
```

## Control flow and data flow

With `dump.graph.full=true` each block is a group with a node for every argument and instruction. Red edges are control
flow, green ones go from a value to the instructions that use it. Constants are part of the instruction that uses them.

```mermaid
flowchart TD
subgraph f0["execute"]
subgraph f0_g0["Block 0"]
  f0_b0["Start"]
  style f0_b0 fill:#e98693,color:#1a1919
  f0_i0["%0: i32"]
  style f0_i0 fill:#d7ede7,color:#1a1919
  f0_i1["%1: i32"]
  style f0_i1 fill:#d7ede7,color:#1a1919
  f0_i2["br ^b1(0:i32, 0:i32)"]
  style f0_i2 fill:#e98693,color:#1a1919
end
subgraph f0_g1["Block 1"]
  f0_b1["Start"]
  style f0_b1 fill:#e98693,color:#1a1919
  f0_i3["%3: i32"]
  style f0_i3 fill:#d7ede7,color:#1a1919
  f0_i4["%4: i32"]
  style f0_i4 fill:#d7ede7,color:#1a1919
  f0_i5["%5 = cmp.lt.s %3, %0"]
  style f0_i5 fill:#3cb4a4,color:#1a1919
  f0_i6["condbr %5, ^b2, ^b3 prob 2147483647"]
  style f0_i6 fill:#e98693,color:#1a1919
end
subgraph f0_g2["Block 2"]
  f0_b2["Start"]
  style f0_b2 fill:#e98693,color:#1a1919
  f0_i7["%7 = call #35;c0(%4, %1)"]
  style f0_i7 fill:#da2d4f,color:white
  f0_i8["%8 = add %3, 1:i32"]
  style f0_i8 fill:#3cb4a4,color:#1a1919
  f0_i9["br ^b1(%8, %7)"]
  style f0_i9 fill:#e98693,color:#1a1919
end
subgraph f0_g3["Block 3"]
  f0_b3["Start"]
  style f0_b3 fill:#e98693,color:#1a1919
  f0_i10["ret %4"]
  style f0_i10 fill:#e98693,color:#1a1919
end
end
  f0_i2 --> f0_b1
  linkStyle 0 stroke:#da2d4f,stroke-width:2px
  f0_b0 --> f0_i2
  linkStyle 1 stroke:#da2d4f,stroke-width:2px
  f0_i3 --> f0_i5
  linkStyle 2 stroke:#3cb4a4,stroke-width:1px
  f0_i0 --> f0_i5
  linkStyle 3 stroke:#3cb4a4,stroke-width:1px
  f0_i6 -- true --> f0_b2
  linkStyle 4 stroke:#da2d4f,stroke-width:2px
  f0_i6 -- false --> f0_b3
  linkStyle 5 stroke:#da2d4f,stroke-width:2px
  f0_i5 --> f0_i6
  linkStyle 6 stroke:#3cb4a4,stroke-width:1px
  f0_b1 --> f0_i6
  linkStyle 7 stroke:#da2d4f,stroke-width:2px
  f0_i4 --> f0_i7
  linkStyle 8 stroke:#3cb4a4,stroke-width:1px
  f0_i1 --> f0_i7
  linkStyle 9 stroke:#3cb4a4,stroke-width:1px
  f0_i3 --> f0_i8
  linkStyle 10 stroke:#3cb4a4,stroke-width:1px
  f0_i9 --> f0_b1
  linkStyle 11 stroke:#da2d4f,stroke-width:2px
  f0_i8 --> f0_i9
  linkStyle 12 stroke:#3cb4a4,stroke-width:1px
  f0_i7 --> f0_i9
  linkStyle 13 stroke:#3cb4a4,stroke-width:1px
  f0_b2 --> f0_i9
  linkStyle 14 stroke:#da2d4f,stroke-width:2px
  f0_i4 --> f0_i10
  linkStyle 15 stroke:#3cb4a4,stroke-width:1px
  f0_b3 --> f0_i10
  linkStyle 16 stroke:#da2d4f,stroke-width:2px
```
