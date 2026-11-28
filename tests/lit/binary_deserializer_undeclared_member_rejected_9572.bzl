// fix #9572 (stdlib §2.14 / §2.15, v0.360; language spec §26.5 rule 1): an
// undeclared member call on `BinaryDeserializer` names no member.
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// CHECK: no member `Foo` on `BinaryDeserializer`
module M;
import System.Serialization;
public class Program
  public static method Main()
    var b: array<byte> := [1, 2];
    using var d := new BinaryDeserializer(b.AsReadOnlySpan());
    d.Foo();
  end Main;
end Program;
