//! case: s14_2_9978
//! doc: spec
//! section: 14.2
//! title: a class implementing an interface extending ISerializer is reached through an interface receiver
//! rule: spec §14.2 (v0.361) rule 1 (spec line 2647): "**T is a class** that lists I (or any interface extending I) in
//!   its inheritance clause, that inherits from a class which conforms to I, or that conforms **implicitly** — every
//!   class conforms to `IDisposable` without listing it ([§28.2](#sec-the-idisposable-contract)). Implementation may be
//!   direct (the class declares the matching members), inherited (a base class declares them), or compiler-generated
//!   (the implicit `Dispose`)."
//! cites: 14.2, 5.1, 11.2, 2.14
//! expect: run
//! output: str:ab
//!   done
//! notes: Harvested from the #10722 review (r46-rev-10722), probe p11_iface_extends_twin. THE SPEC'S VERDICT: ADMIT.
//!   THE DECIDING SENTENCES: §14.2 rule 1's first arm — a class conforms to I when it "lists I (or any interface
//!   extending I) in its inheritance clause". `IFoo` extends `ISerializer`, and `Impl` lists `IFoo` in its inheritance
//!   clause and declares the whole §2.14 surface, so `Impl` conforms to `ISerializer` through the extension chain, and
//!   §5.1's row makes the conversion available. The receiver is typed `ISerializer`, so the call reaches the
//!   receiver's own `WriteString`, which prints `str:ab`, and the program then prints `done`. This is the
//!   accepting twin of s5_1_9970: the control that must STAY admitted, so it belongs in the corpus and not in a gtest
//!   row. It is admitted on BOTH arms, so it is a row that guards the fix against over-refusal — it is effective only
//!   once it is banked `pass`. MEASURED on the base (this tree, 99aad29b1): the program compiles, runs, and prints
//!   `str:ab` / `done`. MEASURED on the #10722 fix tip (2dc75a654): the same.
module Conf;
public interface IFoo: ISerializer
end IFoo;
public class Impl: IFoo
  public method WriteInt(value: long) Console.WriteLine("int"); end WriteInt;
  public method WriteUInt(value: ulong) Console.WriteLine("uint"); end WriteUInt;
  public method WriteFloat(value: double) Console.WriteLine("float"); end WriteFloat;
  public method WriteDecimal(value: decimal) Console.WriteLine("dec"); end WriteDecimal;
  public method WriteBool(value: bool) Console.WriteLine("bool"); end WriteBool;
  public method WriteString(value: string) Console.WriteLine("str:" + value); end WriteString;
  public method WriteChar(value: char) Console.WriteLine("char"); end WriteChar;
  public method WriteNull() Console.WriteLine("null"); end WriteNull;
  public method BeginObject(fieldCount: int) Console.WriteLine("bo"); end BeginObject;
  public method WriteFieldName(name: string) Console.WriteLine("fn"); end WriteFieldName;
  public method EndObject() Console.WriteLine("eo"); end EndObject;
  public method BeginArray(elementCount: int) Console.WriteLine("ba"); end BeginArray;
  public method EndArray() Console.WriteLine("ea"); end EndArray;
end Impl;
public class Program
  public static method Main(): int
    var s: ISerializer := new Impl();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
