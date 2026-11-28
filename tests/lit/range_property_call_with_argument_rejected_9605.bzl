// fix #9605 (stdlib §9.8, language spec §26.5 rule 1, §22.6, v0.360): a call
// that supplies an argument to a `Range<T>` property is refused with the house
// "takes no arguments" arm, not a degraded `null` and not the #2457 backstop.
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// CHECK: `Start` on `Range` is an instance member of the receiver's declared type
// CHECK: The instance member takes no arguments, but this call supplies 1
// CHECK: `Step` on `Range` is an instance member of the receiver's declared type
// CHECK-NOT: produced no value
// CHECK-NOT: internal:
module M;
public class Program
  public static method Main()
    var r := 1..10 step 2;
    Console.WriteLine($"{r.Start(5)}");
    Console.WriteLine($"{r.Step(5)}");
  end Main;
end Program;
