; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

define signext i32 @execute(i32 %0, i32 %1) local_unnamed_addr #0 {
  %3 = tail call double @runtimeFunc0(i32 %0, i32 %1)
  %4 = fcmp oge double %3, 0x41E0000000000000
  %5 = fcmp olt double %3, 0xC1E0000000000000
  %6 = fcmp oge double %3, 0xC1E0000000000000
  %7 = fcmp olt double %3, 0x41E0000000000000
  %8 = and i1 %7, %6
  %9 = fptosi double %3 to i32
  %10 = select i1 %8, i32 %9, i32 0
  %11 = select i1 %5, i32 -2147483648, i32 %10
  %12 = select i1 %4, i32 2147483647, i32 %11
  ret i32 %12
}

; Function Attrs: memory(readwrite)
declare double @runtimeFunc0(i32, i32) local_unnamed_addr #1

attributes #1 = { memory(readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
