//! case: s14_1_9313
//! doc: spec
//! section: 14.1
//! title: a derived class stores into inherited fields of a closed generic base by setter and assignment
//! rule: The declaring class and all classes derived from it
//! cites: 14.1, 12.1, 14.2
//! expect: run
//! output: 0
//! issue: 9977
//! notes: A base clause is an instantiation site (§14.1), and a `protected` member is visible to every
//!   derived class (§14.2 visibility table), so a derived class reads an inherited field of a closed
//!   generic base in its property accessors, methods, constructor, `this.` and `base.` forms, with
//!   the value the base declared. Trace per iteration: c.I := 4 stores 4 + 1 = 5; Bump adds 5 to 5
//!   and then 1 more, 11; S is s0 + ! ; O reads the owned Item's v = 3; T2 reads a_t = hello. So no
//!   check fails and the count is 0. Harvested from the #9977 review (rev-m17m18, probe p3); the loop
//!   makes a wrong-layout store corrupt a neighbouring field.
module Conf;

public class Item
  public v: int := 3;
end Item;

public abstract class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  protected owned a_o: Item? := null;
  protected a_s: string := "s0";
  public constructor(t: T) a_t := t; a_o := new Item(); end constructor;
end A;

public class C: A<string>
  public constructor(t: string) base(t); end constructor;
  public property I: int
    get => a_i;
    set => do
      a_i := value + 1;
    end;
  end I;
  public method Bump(): int
    a_i := a_i + 5;
    a_s := a_s + "!";
    this.a_i := this.a_i + 1;
    return a_i;
  end Bump;
  public method S(): string => a_s;
  public method O(): int => a_o!.v;
  public property T2: string => a_t;
end C;

public class Program
  public static method Main()
    var k := 0;
    var bad := 0;
    while k < 200 do
      using var c := new C("hello");
      c.I := 4;
      if c.I <> 5 then bad := bad + 1; end if;
      if c.Bump() <> 11 then bad := bad + 1; end if;
      if c.S() <> "s0!" then bad := bad + 1; end if;
      if c.O() <> 3 then bad := bad + 1; end if;
      if c.T2 <> "hello" then bad := bad + 1; end if;
      k := k + 1;
    end while;
    Console.WriteLine(bad);
  end Main;
end Program;
