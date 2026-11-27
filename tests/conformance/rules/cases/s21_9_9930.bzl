//! case: s21_9_9930
//! doc: spec
//! section: 21.9
//! title: a discarded borrowed field read or borrowed-return call leaves the field intact, 200x
//! rule: If the result is an owned value — a class instance, an interface-typed value, or a move-only
//!   value
//! cites: 21.9, 28.3.11
//! expect: run
//! output: holderx
//!   7
//! notes: Harvested from the #9517 review (r43-rev-m213-9517, probe a_borrowed_call). h.Get() returns
//!   the record in the field V by borrow, so the discarded statement and the _ := form have no owned
//!   result to dispose, while h.Copy() and h.Copy2() construct fresh records that are disposed at the
//!   end of their statements. After 200 rounds the field still reads holderx and its Length is 7.
module Conf;

public record N(s: string, n: int);

public class Holder
  public V: N := new N("holder" + "x", 1);
  public method Get(): N => this.V;
  public method Copy(): N => new N(this.V.s, 2);

  public method Copy2(): N
    return new N(this.V.s, 3);
  end Copy2;
end Holder;

public class Program
  public static method Main()
    var h := new Holder();
    var i := 0;
    while i < 200 do
      h.Get();
      h.Copy();
      h.Copy2();
      _ := h.Get();
      _ := h.Copy();
      i := i + 1;
    end while;
    Console.WriteLine(h.V.s);
    Console.WriteLine(h.Get().s.Length);
  end Main;
end Program;
