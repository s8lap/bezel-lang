//! case: l2_15_9984
//! doc: stdlib
//! section: 2.15
//! title: a lenient binary deserializer skips unknown array, polymorphic and string-array fields
//! rule: When set, the deserializer skips an unrecognized field's value
//! cites: 2.15, 2.14, 9.8
//! expect: run
//! stdout: 1 2 9 1 2 six 2 t1 77
//! notes: Harvested from the #9509 review (r43-rev-c306-f6bin, probe p5 lenient half, one pass).
//!   The class Narrow reads x and y and skips the unknown items, sh and tags (nested
//!   object/array structure, a polymorphic value); Holder then reads a polymorphic Circle
//!   (kind 1), and Wide reads itself back (2 leaves, second B is six; Square, kind 2; tag t1),
//!   then the int 77. Trace: 1 2 | 9 1 | 2 six 2 t1 | 77.
module Conf;

import System.Serialization;

public record Leaf(A: int, B: string): ISerializable, IDeserializable;
public abstract class Shape : ISerializable, IDeserializable
  polymorphic("circle": Circle, "square": Square);
  public abstract method Kind(): int;
end Shape;
public class Circle : Shape, ISerializable, IDeserializable
  public property Name: string;
  public property Radius: double;
  public constructor(name: string, radius: double) Name := name; Radius := radius; end constructor;
  public override method Kind(): int return 1; end Kind;
end Circle;
public class Square : Shape, ISerializable, IDeserializable
  public property Side: double;
  public constructor(side: double) Side := side; end constructor;
  public override method Kind(): int return 2; end Kind;
end Square;
public class Wide(x: int, owned items: Array<Leaf>, owned sh: Shape, owned tags: Array<string>, y: int): ISerializable, IDeserializable
  public property X: int => x;
  public owned Items: Array<Leaf> := items;
  public owned Sh: Shape := sh;
  public owned Tags: Array<string> := tags;
  public property Y: int => y;
end Wide;
public class Narrow(x: int, y: int): ISerializable, IDeserializable
  public property X: int => x;
  public property Y: int => y;
end Narrow;
public class Holder(owned sh: Shape, z: int): ISerializable, IDeserializable
  public owned Sh: Shape := sh;
  public property Z: int => z;
end Holder;

public class Program
  public static method Main()
    using var w := new Wide(1, new Array<Leaf>(), new Square(4.0), new Array<string>(), 2);
    w.Items.Add(new Leaf(5, "fi" + "ve"));
    w.Items.Add(new Leaf(6, "si" + "x"));
    w.Tags.Add("t" + "1");
    using var h := new Holder(new Circle("c" + "c", 1.5), 9);
    using var s := new BinarySerializer();
    w.Serialize(s);
    h.Serialize(s);
    w.Serialize(s);
    s.WriteInt(77);
    using var bytes := s.ToBytes();
    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan(), true);
    using var q := Narrow.Deserialize(d);
    using var h2 := Holder.Deserialize(d);
    using var w2 := Wide.Deserialize(d);
    var t := d.ReadInt();
    Console.WriteLine($"{q.X} {q.Y} {h2.Z} {h2.Sh.Kind()} {w2.Items.Count} {w2.Items[1].B} {w2.Sh.Kind()} {w2.Tags[0]} {t}");
  end Main;
end Program;
