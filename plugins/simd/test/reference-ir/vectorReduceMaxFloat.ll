; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: read)
define float @execute(ptr readonly %0) local_unnamed_addr #0 {
  %2 = load <16 x float>, ptr %0, align 4
  %3 = shufflevector <16 x float> %2, <16 x float> poison, <16 x i32> <i32 8, i32 9, i32 10, i32 11, i32 12, i32 13, i32 14, i32 15, i32 8, i32 9, i32 10, i32 11, i32 12, i32 13, i32 14, i32 15>
  %4 = fcmp olt <16 x float> %2, %3
  %5 = select <16 x i1> %4, <16 x float> %3, <16 x float> %2
  %6 = shufflevector <16 x float> %5, <16 x float> poison, <16 x i32> <i32 4, i32 5, i32 6, i32 7, i32 4, i32 5, i32 6, i32 7, i32 8, i32 9, i32 10, i32 11, i32 12, i32 13, i32 14, i32 15>
  %7 = fcmp olt <16 x float> %5, %6
  %8 = select <16 x i1> %7, <16 x float> %6, <16 x float> %5
  %9 = shufflevector <16 x float> %8, <16 x float> poison, <16 x i32> <i32 2, i32 3, i32 2, i32 3, i32 4, i32 5, i32 6, i32 7, i32 8, i32 9, i32 10, i32 11, i32 12, i32 13, i32 14, i32 15>
  %10 = fcmp olt <16 x float> %8, %9
  %11 = select <16 x i1> %10, <16 x float> %9, <16 x float> %8
  %12 = shufflevector <16 x float> %11, <16 x float> poison, <16 x i32> <i32 1, i32 1, i32 2, i32 3, i32 4, i32 5, i32 6, i32 7, i32 8, i32 9, i32 10, i32 11, i32 12, i32 13, i32 14, i32 15>
  %13 = fcmp olt <16 x float> %11, %12
  %14 = select <16 x i1> %13, <16 x float> %12, <16 x float> %11
  %15 = extractelement <16 x float> %14, i64 0
  ret float %15
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
