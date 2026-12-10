; ModuleID = 'i8080'
source_filename = "i8080"

%i8080.state = type { i8, i8, i8, i8, i8, i8, i8, i8, i16, i16, i8, i8 }

define void @i8080_start(ptr %state, ptr %memory) {
entry:
  %0 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 0
  %1 = load i8, ptr %0, align 1
  %2 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 1
  %3 = load i8, ptr %2, align 1
  %4 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 2
  %5 = load i8, ptr %4, align 1
  %6 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 3
  %7 = load i8, ptr %6, align 1
  %8 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 4
  %9 = load i8, ptr %8, align 1
  %10 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 5
  %11 = load i8, ptr %10, align 1
  %12 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 6
  %13 = load i8, ptr %12, align 1
  %14 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 7
  %15 = load i8, ptr %14, align 1
  %16 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 8
  %17 = load i16, ptr %16, align 2
  %18 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 9
  %19 = load i16, ptr %18, align 2
  %20 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 10
  %21 = load i8, ptr %20, align 1
  %22 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 11
  %23 = load i8, ptr %22, align 1
  br label %bb_0

exit:                                             ; preds = %bb_4
  %24 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 0
  store i8 %39, ptr %24, align 1
  %25 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 1
  store i8 %3, ptr %25, align 1
  %26 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 2
  store i8 %5, ptr %26, align 1
  %27 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 3
  store i8 %7, ptr %27, align 1
  %28 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 4
  store i8 %9, ptr %28, align 1
  %29 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 5
  store i8 %11, ptr %29, align 1
  %30 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 6
  store i8 %13, ptr %30, align 1
  %31 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 7
  store i8 %65, ptr %31, align 1
  %32 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 8
  store i16 %17, ptr %32, align 2
  %33 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 9
  store i16 5, ptr %33, align 2
  %34 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 10
  store i8 %21, ptr %34, align 1
  %35 = getelementptr inbounds nuw %i8080.state, ptr %state, i32 0, i32 11
  store i8 1, ptr %35, align 1
  ret void

bb_0:                                             ; preds = %entry
  br label %bb_2

bb_2:                                             ; preds = %bb_0
  %36 = zext i8 5 to i16
  %37 = add i16 %36, 3
  %38 = add i16 %37, 0
  %39 = trunc i16 %38 to i8
  %40 = icmp ugt i16 %38, 255
  %41 = and i16 %36, 15
  %42 = add i16 %41, 3
  %43 = add i16 %42, 0
  %44 = icmp ugt i16 %43, 15
  %45 = and i8 %39, -128
  %46 = icmp ne i8 %45, 0
  %47 = icmp eq i8 %39, 0
  %48 = call i8 @llvm.ctpop.i8(i8 %39)
  %49 = and i8 %48, 1
  %50 = icmp eq i8 %49, 0
  %51 = zext i1 %46 to i8
  %52 = shl i8 %51, 7
  %53 = or i8 2, %52
  %54 = zext i1 %47 to i8
  %55 = shl i8 %54, 6
  %56 = or i8 %53, %55
  %57 = zext i1 %44 to i8
  %58 = shl i8 %57, 4
  %59 = or i8 %56, %58
  %60 = zext i1 %50 to i8
  %61 = shl i8 %60, 2
  %62 = or i8 %59, %61
  %63 = zext i1 %40 to i8
  %64 = shl i8 %63, 0
  %65 = or i8 %62, %64
  br label %bb_4

bb_4:                                             ; preds = %bb_2
  br label %exit
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i8 @llvm.ctpop.i8(i8) #0

attributes #0 = { nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none) }
