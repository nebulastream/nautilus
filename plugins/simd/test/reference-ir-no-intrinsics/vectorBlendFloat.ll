; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite)
define void @execute(ptr readonly %0, ptr readonly %1, ptr readonly %2, ptr writeonly %3) local_unnamed_addr #0 {
  %5 = getelementptr i8, ptr %0, i64 16
  %6 = getelementptr i8, ptr %0, i64 32
  %7 = getelementptr i8, ptr %0, i64 48
  %8 = getelementptr i8, ptr %1, i64 16
  %9 = getelementptr i8, ptr %1, i64 32
  %10 = getelementptr i8, ptr %1, i64 48
  %11 = getelementptr i8, ptr %2, i64 16
  %12 = getelementptr i8, ptr %2, i64 32
  %13 = getelementptr i8, ptr %2, i64 48
  %14 = load <4 x float>, ptr %0, align 4
  %15 = load <4 x float>, ptr %1, align 4
  %16 = load <4 x i32>, ptr %2, align 4
  %17 = icmp eq <4 x i32> %16, zeroinitializer
  %18 = select <4 x i1> %17, <4 x float> %15, <4 x float> %14
  %19 = getelementptr i8, ptr %3, i64 16
  %20 = load <4 x float>, ptr %5, align 4
  %21 = load <4 x float>, ptr %8, align 4
  %22 = load <4 x i32>, ptr %11, align 4
  %23 = icmp eq <4 x i32> %22, zeroinitializer
  %24 = select <4 x i1> %23, <4 x float> %21, <4 x float> %20
  %25 = getelementptr i8, ptr %3, i64 32
  %26 = load <4 x float>, ptr %6, align 4
  %27 = load <4 x float>, ptr %9, align 4
  %28 = load <4 x i32>, ptr %12, align 4
  %29 = icmp eq <4 x i32> %28, zeroinitializer
  %30 = select <4 x i1> %29, <4 x float> %27, <4 x float> %26
  %31 = getelementptr i8, ptr %3, i64 48
  %32 = load <4 x float>, ptr %7, align 4
  %33 = load <4 x float>, ptr %10, align 4
  %34 = load <4 x i32>, ptr %13, align 4
  %35 = icmp eq <4 x i32> %34, zeroinitializer
  %36 = select <4 x i1> %35, <4 x float> %33, <4 x float> %32
  store <4 x float> %18, ptr %3, align 4
  store <4 x float> %24, ptr %19, align 4
  store <4 x float> %30, ptr %25, align 4
  store <4 x float> %36, ptr %31, align 4
  ret void
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
