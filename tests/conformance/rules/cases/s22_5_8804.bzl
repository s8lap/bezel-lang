//! case: s22_5_8804
//! doc: spec
//! section: 22.5
//! title: a record named T is a type, not a type parameter, at a field and a
//!   parameter default
//! rule: A default-value expression must be type-compatible with the
//!   parameter's declared type
//! cites: 22.5, 2.7
//! expect: run
//! stdout: 13
//! issue: 10453
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m24_admit_record_named_T).
module Conf;
// trace: T is the record declared at module level; Box declares the type parameter U only, so T is not a type parameter. T(1) and T(3) are T-typed, hence compatible with the field and the parameter. b.V.A = 1, b.F().A = 3, concatenation 13.

public record T(A: int);
public class Box<U>
  public V: T := new T(1);
  public method F(z: T := new T(3)): T
    return z;
  end F;
end Box;
public class Program
  public static method Main()
    var b := new Box<string>();
    Console.WriteLine(b.V.A.ToString() + b.F().A.ToString());
  end Main;
end Program;
