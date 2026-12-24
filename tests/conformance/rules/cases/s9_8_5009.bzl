//! case: s9_8_5009
//! doc: spec
//! section: 9.8
//! title: a derived instance behind an owning-collection component raises SerializationException
//! rule: The synthesized `Serialize` of a class `C` with no `polymorphic`
//!   registry of its own writes `C`'s form, and raises
//!   `SerializationException` when the receiver's run-time type is a class
//!   derived from `C`, because that form omits the derived class's own
//!   components and reads back as a `C`. … It holds however the member is
//!   reached: as a component's `Serialize`, through a `C`-typed receiver, or as
//!   the member a derived class inherits.
//! cites: 9.8, 12.8
//! expect: run
//! stdout: SER
//! notes: the owning-collection component path of the rule s9_8_0047 pins for
//!   a `C`-typed receiver; rv-minimax-I/g2/b06_arr_der.bzl.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
public class Base: ISerializable
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Base;
public class Derived: Base
  public constructor(v: int) base(v); end constructor;
end Derived;
public class Holder: ISerializable
  public owned X: OwningArray<Base>;
  public constructor(owned x: OwningArray<Base>) X := x; end constructor;
end Holder;
public class Program
  public static method Main(): int
    using var h := new Holder([new Derived(1)]);
    try
      using var s := new JsonSerializer();
      h.Serialize(s);
      Console.WriteLine(s.ToString());
    catch
      SerializationException => Console.WriteLine("SER")
    end;
    return 0;
  end Main;
end Program;
