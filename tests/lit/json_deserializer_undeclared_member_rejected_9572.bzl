// fix #9572 (stdlib §2.14 / §2.15, v0.360; language spec §26.5 rule 1): an
// undeclared member call on `JsonDeserializer` names no member and is a
// compile error; it must not compile and be silently dropped.
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// CHECK: no member `Foo` on `JsonDeserializer`
module M;
import System.Serialization;
public class Program
  public static method Main()
    using var d := new JsonDeserializer("1");
    d.Foo();
    var e := d.ReadInt();
    Console.WriteLine(e);
  end Main;
end Program;
