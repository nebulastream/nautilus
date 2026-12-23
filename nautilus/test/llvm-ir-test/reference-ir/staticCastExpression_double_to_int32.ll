; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define signext i32 @execute(double %0) local_unnamed_addr #0 {
  %2 = fcmp ogt double %0, 0xC1E0000000000000
  %3 = select i1 %2, double %0, double 0xC1E0000000000000
  %4 = fcmp olt double %3, 0x41DFFFFFFFC00000
  %5 = select i1 %4, double %3, double 0x41DFFFFFFFC00000
  %6 = fptosi double %5 to i32
  %7 = fcmp uno double %0, 0.000000e+00
  %8 = select i1 %7, i32 0, i32 %6
  ret i32 %8
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
