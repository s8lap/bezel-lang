//! case: s5_1_9979
//! doc: spec
//! section: 5.1
//! title: a class that declares the ISerializer surface without listing the head does not convert to it
//! rule: §5.1 (spec line 739) "**a type to an interface it implements or conforms to**: classes by declaration or
//!   inheritance ([§11.2](#sec-interface-declaration), including the compiler-generated `IDisposable`,
//!   [§28.2](#sec-the-idisposable-contract))" — and §14.2 rule 1 (spec line 2647) "**T is a class** that lists I (or any
//!   interface extending I) in its inheritance clause, that inherits from a class which conforms to I, or that conforms
//!   **implicitly** — every class conforms to `IDisposable` without listing it ([§28.2](#sec-the-idisposable-contract)).
//!   Implementation may be direct (the class declares the matching members), inherited (a base class declares them), or
//!   compiler-generated (the implicit `Dispose`)."
//! cites: 5.1, 11.2, 14.2, 2.14
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10722
//! notes: Harvested from the #10722 review (r46-rev-10722), probe p05_full_nolist. THE SPEC'S VERDICT: REJECT.
//!   THE DECIDING SENTENCES: rule 1 takes a class's conformance from its INHERITANCE CLAUSE — the class must list I
//!   (or an interface extending I), or inherit from a class that conforms to I, or conform implicitly, which that
//!   sentence limits to `IDisposable`. `MySer` declares all thirteen §2.14 members but lists NO interface and
//!   inherits from nothing, so it does not conform: the last sentence of rule 1 says how an implementation may be
//!   supplied (direct, inherited, compiler-generated), not that declaring the members creates the conformance, and
//!   §5.1's row is unavailable without the conformance. This is the shape the ordinary (user-interface) path already
//!   refuses, and the §2.14 path admitted it.
//!   MEASURED on the base (this tree, 99aad29b1): the program COMPILES (rc=0) with no diagnostic, and the run dies by
//!   SIGSEGV (exit 139) at the call — the compiler admits what the spec refuses. MEASURED on the #10722 fix tip
//!   (2dc75a654): REFUSED (rc=1) with "the initializer for `s` has a type that is not implicitly convertible to the
//!   target type (§5.1)". Banked `fail` against #10722, turning `pass` when the fix lands.
module Conf;
public class MySer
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
end MySer;
public class Program
  public static method Main(): int
    var s: ISerializer := new MySer();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
