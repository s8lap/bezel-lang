//! case: s14_2_9801
//! doc: spec
//! section: 14.2
//! title: a class whose generic base supplies the ISerializer surface conforms through it
//! rule: spec §14.2 (v0.361) rule 1: "Implementation may be direct (the class declares the matching members),
//!   inherited (a base class declares them), or compiler-generated (the implicit `Dispose`)" — and §14.1
//!   (v0.361): "A generic type is instantiated by being **named**, not only by being constructed", a base clause
//!   being one of the sites that forms an instantiation.
//! cites: 14.2, 14.1, 11.2, 12.1, 2.14
//! expect: run
//! output: str:ab
//!   done
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe f1_agent_generic_base). The
//!   base-clause substitution the #10244 fix closed: the inherited member is the base's, substituted at the base
//!   clause. Its reject twin is s11_2_9806 and its ordinary-interface twin is s14_2_9802.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, among them `method WriteInt(value: long);`. GBase<T>
// declares a WriteInt(value: T) and the rest of the surface, and MySer lists `GBase<long>` and ISerializer in its
// inheritance clause. §14.1 makes the base clause an instantiation site — "A generic type is instantiated by being
// **named**, not only by being constructed", and the list of sites names "in a base clause or interface list" —
// so the base MySer inherits from is GBase<long> and
// the member it inherits is GBase's WriteInt(value: long), spelled exactly as the surface requires. §14.2 rule 1
// gives the conformance its form: "Implementation may be direct (the class declares the matching members), inherited
// (a base class declares them), or compiler-generated (the implicit `Dispose`)" — the inherited arm is the one that
// applies here, so MySer conforms to the ISerializer it lists. The receiver is typed ISerializer, so the call
// reaches the receiver's own inherited WriteString, which prints `str:ab`, and the program then prints `done`.
// MEASURED on the staging tip (ea8020407): the program compiles, runs, and prints `str:ab` / `done`. The mutant —
// the same program with the base clause naming `GBase<string>`, so the inherited member is WriteInt(value: string)
// and matches nothing — was measured to be refused at MySer's declaration, so the case discriminates on the
// compile rc.
public class GBase<T>
  public method WriteInt(value: T) Console.WriteLine("int"); end WriteInt;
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
end GBase;
public class MySer: GBase<long>, ISerializer
end MySer;
public class Program
  public static method Main(): int
    var s: ISerializer := new MySer();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
