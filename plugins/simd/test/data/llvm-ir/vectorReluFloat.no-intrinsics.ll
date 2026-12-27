; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite)
define void @execute(ptr readonly %0, ptr readonly %1, ptr writeonly %2) local_unnamed_addr #0 {
  %4 = getelementptr i8, ptr %0, i64 16
  %5 = getelementptr i8, ptr %0, i64 32
  %6 = getelementptr i8, ptr %0, i64 48
  %7 = getelementptr i8, ptr %1, i64 16
  %8 = getelementptr i8, ptr %1, i64 32
  %9 = getelementptr i8, ptr %1, i64 48
  %10 = load <4 x float>, ptr %0, align 4
  %11 = load <4 x float>, ptr %1, align 4
  %12 = fcmp ogt <4 x float> %10, %11
  %13 = select <4 x i1> %12, <4 x float> %10, <4 x float> %11
  %14 = getelementptr i8, ptr %2, i64 16
  %15 = load <4 x float>, ptr %4, align 4
  %16 = load <4 x float>, ptr %7, align 4
  %17 = fcmp ogt <4 x float> %15, %16
  %18 = select <4 x i1> %17, <4 x float> %15, <4 x float> %16
  %19 = getelementptr i8, ptr %2, i64 32
  %20 = load <4 x float>, ptr %5, align 4
  %21 = load <4 x float>, ptr %8, align 4
  %22 = fcmp ogt <4 x float> %20, %21
  %23 = select <4 x i1> %22, <4 x float> %20, <4 x float> %21
  %24 = getelementptr i8, ptr %2, i64 48
  %25 = load <4 x float>, ptr %6, align 4
  %26 = load <4 x float>, ptr %9, align 4
  %27 = fcmp ogt <4 x float> %25, %26
  %28 = select <4 x i1> %27, <4 x float> %25, <4 x float> %26
  store <4 x float> %13, ptr %2, align 4
  store <4 x float> %18, ptr %14, align 4
  store <4 x float> %23, ptr %19, align 4
  store <4 x float> %28, ptr %24, align 4
  ret void
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
