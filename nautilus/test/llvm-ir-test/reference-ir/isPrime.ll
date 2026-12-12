; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

define noundef zeroext i1 @execute(i32 %0) local_unnamed_addr #0 {
  %2 = icmp slt i32 %0, 2
  br i1 %2, label %.loopexit, label %.preheader

.preheader:                                       ; preds = %1
  %.not1 = icmp samesign ult i32 %0, 4
  br i1 %.not1, label %.loopexit, label %.lr.ph

.loopexit:                                        ; preds = %4, %11, %.preheader, %1
  %3 = phi i1 [ false, %1 ], [ true, %.preheader ], [ %.not4.not, %11 ], [ %.not4.not, %4 ]
  ret i1 %3

4:                                                ; preds = %11
  %5 = add i32 %7, 1
  %6 = mul i32 %5, %5
  %.not = icmp sgt i32 %6, %0
  br i1 %.not, label %.loopexit, label %.lr.ph

.lr.ph:                                           ; preds = %.preheader, %4
  %7 = phi i32 [ %5, %4 ], [ 2, %.preheader ]
  %8 = icmp eq i32 %7, -1
  %9 = icmp eq i32 %7, 0
  br i1 %9, label %10, label %11

10:                                               ; preds = %.lr.ph
  tail call void @runtimeFunc0()
  br label %11

11:                                               ; preds = %10, %.lr.ph
  %12 = select i1 %8, i32 1, i32 %7
  %13 = srem i32 %0, %12
  %.not4.not = icmp ne i32 %13, 0
  br i1 %.not4.not, label %4, label %.loopexit
}

; Function Attrs: memory(readwrite)
declare void @runtimeFunc0() local_unnamed_addr #1

attributes #1 = { memory(readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
