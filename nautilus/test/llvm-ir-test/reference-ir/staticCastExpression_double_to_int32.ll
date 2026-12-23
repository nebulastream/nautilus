; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define signext i32 @execute(double %0) local_unnamed_addr #0 {
  %2 = fcmp oge double %0, 0x41E0000000000000
  %3 = fcmp olt double %0, 0xC1E0000000000000
  %4 = fcmp oge double %0, 0xC1E0000000000000
  %5 = fcmp olt double %0, 0x41E0000000000000
  %6 = and i1 %5, %4
  %7 = fptosi double %0 to i32
  %8 = select i1 %6, i32 %7, i32 0
  %9 = select i1 %3, i32 -2147483648, i32 %8
  %10 = select i1 %2, i32 2147483647, i32 %9
  ret i32 %10
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
