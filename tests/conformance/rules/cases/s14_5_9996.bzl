//! case: s14_5_9996
//! doc: spec
//! section: 14.5
//! title: an extension over a generic record: the block parameter bound from the receiver types the lambda
//! rule: the resulting substitution is in force while the method-level parameters are inferred below.
//! cites: 14.5, 26.4
//! expect: run
//! output: 3
//!   6
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe h_gen_record). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run.
module Conf;
// trace: b: Box<string> binds E := string. Ap: the lambda s => s.Length is int so R := int, f("hey") = 3. Ap2: u := 2 binds U := int, the lambda returns s.Length * k = 3 * 2 = 6.
record Box<T>(V: T);

extension Box<E>
  public method Ap<R>(f: (E) -> R): R
    return f(this.V);
  end Ap;
  public method Ap2<U, R>(u: U, f: (E, U) -> R): R
    return f(this.V, u);
  end Ap2;
end;

public class Program
  public static method Main()
    var b := new Box<string>("hey");
    Console.WriteLine(b.Ap(lambda(s) => s.Length).ToString());
    Console.WriteLine(b.Ap2(2, lambda(s, k) => s.Length * k).ToString());
  end Main;
end Program;
