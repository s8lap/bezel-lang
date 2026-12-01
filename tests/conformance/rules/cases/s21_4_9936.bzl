//! case: s21_4_9936
//! doc: spec
//! section: 21.4
//! title: an Object annotation over non-nullable class and value elements is admitted
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 8.6
//! expect: run
//! output: 1
//!   2
//!   1
//! issue: 10018
//! notes: Harvested from the #10018 review (rev-m31, probes p06b, p03 and p11). Boundary twin of
//!   s21_4_9930 to s21_4_9934: the same `: Object` annotation over a NON-nullable element is the
//!   plain any-type-to-Object conversion (class directly, int by boxing), and over an
//!   Array<Object> element it is identity.
module Conf;
// trace: na holds one Animal: 1 iteration. ni holds 1 and 2: 2 iterations. no holds one Object: 1

public class Animal
end Animal;

public class Program
  public static method Main()
    using var a := new Animal();
    var na := new Array<Animal>();
    na.Add(a);
    var c1 := 0;
    for var x: Object in na do
      c1 := c1 + 1;
    end for;
    Console.WriteLine(c1);
    var ni := new Array<int>();
    ni.Add(1);
    ni.Add(2);
    var c2 := 0;
    for var y: Object in ni do
      c2 := c2 + 1;
    end for;
    Console.WriteLine(c2);
    var no := new Array<Object>();
    no.Add("s");
    var c3 := 0;
    for var z: Object in no do
      c3 := c3 + 1;
    end for;
    Console.WriteLine(c3);
  end Main;
end Program;
