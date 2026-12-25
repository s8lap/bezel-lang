//! case: s11_1_6401
//! doc: spec
//! section: 11.1
//! title: a class lists two instantiations of one generic interface and answers each
//! rule: A generic interface may be listed at two or more instantiations (`class D:
//!   IComparable<int>, IComparable<string>`), directly or through a base class.
//!   The class still declares one member set, and §11.2's matching rule is
//!   applied once per obligation, each under its own instantiation's
//!   substitution; there is no explicit-implementation form.
//! cites: 11.1, 11.2, 12.9
//! expect: run
//! output: Apup
//!   L5000000000
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program C09, trimmed to
//!   the class hierarchy the two instantiations need. Mx lists ISink<long> and
//!   ISink<Animal>: the class declares one member set, and §11.2's matching rule
//!   runs once per obligation, each under its own instantiation's substitution —
//!   the ISink<long> obligation matches Put(x: long), the ISink<Animal> obligation
//!   matches Put(x: Animal). At the ISink<Pup> instantiation (ISink is
//!   contravariant, so ISink<Animal> reaches ISink<Pup>) the member is Put(x: Pup),
//!   whose implementation is the Animal one, so the call prints Apup; at the
//!   ISink<long> instantiation the member is Put(x: long), printing L5000000000.
module Conf;

public class Animal
  public virtual method Name(): string => "animal";
end Animal;

public class Dog: Animal
  public override method Name(): string => "dog";
end Dog;

public class Pup: Dog
  public override method Name(): string => "pup";
end Pup;

public interface ISink<in T>
  method Put(x: T): string;
end ISink;

public class Mx: ISink<long>, ISink<Animal>
  public method Put(x: long): string => $"L{x}";
  public method Put(x: Animal): string => "A" + x.Name();
end Mx;

public class Program
  public static method Main()
    using var k := new Mx();
    using var g := new Pup();
    var o: Object := k;
    var y := o as ISink<Pup>;
    if y is not null then
      var h: (Pup) -> string := y.Put;
      Console.WriteLine(h(g));
    end;
    var z := o as ISink<long>;
    if z is not null then
      var h2 := z.Put;
      Console.WriteLine(h2(5000000000L));
    end;
  end Main;
end Program;
