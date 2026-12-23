; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: memory(readwrite)
declare double @runtimeFunc0(i32, i32) local_unnamed_addr #0

define signext i32 @execute(i32 %0, i32 %1) local_unnamed_addr #1 {
  %3 = tail call double @runtimeFunc0(i32 %0, i32 %1)
  %4 = fcmp ogt double %3, 0xC1E0000000000000
  %5 = select i1 %4, double %3, double 0xC1E0000000000000
  %6 = fcmp olt double %5, 0x41DFFFFFFFC00000
  %7 = select i1 %6, double %5, double 0x41DFFFFFFFC00000
  %8 = fptosi double %7 to i32
  %9 = fcmp uno double %3, 0.000000e+00
  %10 = select i1 %9, i32 0, i32 %8
  ret i32 %10
}

attributes #0 = { memory(readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
