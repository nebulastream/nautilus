; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite)
declare void @runtimeFunc2(ptr, ptr) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite)
declare void @runtimeFunc1(ptr, ptr, ptr, ptr) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite)
declare void @runtimeFunc0(ptr, ptr) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn
define void @execute(ptr %0, ptr %1, ptr %2, ptr %3) local_unnamed_addr #1 {
  %5 = alloca [64 x i8], align 64
  %6 = alloca [64 x i8], align 64
  %7 = alloca [64 x i8], align 64
  %8 = alloca [64 x i8], align 64
  call void @runtimeFunc0(ptr nonnull %5, ptr %0)
  call void @runtimeFunc0(ptr nonnull %6, ptr %1)
  call void @runtimeFunc0(ptr nonnull %7, ptr %2)
  call void @runtimeFunc1(ptr nonnull %8, ptr nonnull %7, ptr nonnull %5, ptr nonnull %6)
  call void @runtimeFunc2(ptr %3, ptr nonnull %8)
  ret void
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite) }
attributes #1 = { mustprogress nounwind willreturn }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
