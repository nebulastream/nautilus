; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

define signext i32 @execute(i32 %0) local_unnamed_addr #0 {
  %2 = icmp eq i32 %0, 0
  br i1 %2, label %3, label %4

3:                                                ; preds = %1
  tail call void @runtimeFunc0()
  br label %4

4:                                                ; preds = %3, %1
  %.not = icmp eq i32 %0, -1
  %5 = select i1 %.not, i32 1, i32 %0
  %6 = sdiv i32 10, %5
  %7 = icmp sgt i32 %6, 1
  %8 = add i32 %0, -1
  %9 = icmp ult i32 %8, -2
  %10 = and i1 %9, %7
  %11 = zext i1 %10 to i32
  ret i32 %11
}

; Function Attrs: memory(readwrite)
declare void @runtimeFunc0() local_unnamed_addr #1

attributes #1 = { memory(readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
