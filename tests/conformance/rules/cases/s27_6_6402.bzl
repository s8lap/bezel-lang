//! case: s27_6_6402
//! doc: spec
//! section: 27.6
//! title: a method reference at a value converted to a variant interface is formed
//! rule: Method references work for static methods, instance methods (the instance is
//!   captured at formation — by reference for class- or interface-typed receivers
//! cites: 27.6, 12.7, 12.9
//! expect: run
//! stdout: dog
//! notes: Harvested from the rv-10987 review's harvest list, program C08,
//!   trimmed to the first of its two halves. The value is a PD, an
//!   IProd<Dog>, and IProd is covariant, so the conversion to IProd<Animal>
//!   yields the same value; the receiver x is interface-typed, so the
//!   reference captures it by reference and the method it names is PD's Make,
//!   which returns the Dog the PD holds - so the name printed is dog.
module M;

public class Animal
  public virtual method Name(): string => "animal";
end Animal;

public class Dog: Animal
  public override method Name(): string => "dog";
end Dog;

public interface IProd<out T>
  method Make(): T;
end IProd;

public class PD: IProd<Dog>
  private owned _d: Dog := new Dog();

  public method Make(): Dog => _d;
end PD;

public class Program
  public static method Main()
    using var p := new PD();
    var o: Object := p;
    var x := o as IProd<Animal>;
    if x is not null then
      var f := x.Make;
      Console.WriteLine(f().Name());
    end;
  end Main;
end Program;
