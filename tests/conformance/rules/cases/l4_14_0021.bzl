//! case: l4_14_0021
//! doc: stdlib
//! section: 4.14
//! title: assigning a Span's IsEmpty through a parameter is rejected
//! rule: public property IsEmpty: bool => Length = 0;
//! cites: 4.14, 23.2, 17.6
//! expect: reject
//! diagnostic: IsEmpty
//! notes: Harvested from the #9465 review (rev-m05m08, probe r01_span_param_write). Span<T>.IsEmpty is declared
//!   as an expression-bodied property, and 23.2 says the shape of an expression-bodied property already
//!   expresses read-onlyness: it has no setter, so it is not an assignable lvalue (17.6's list: a property
//!   with a setter). The write is the only error ground. Admitting twin: l4_14_0023 reads the same property.
module Conf;

public class Program
  private static method Fill(s: Span<byte>)
    s.IsEmpty := false;
  end Fill;

  public static method Main()
    using var b := new OwningBuffer<byte>(4);
    Fill(b.AsSpan());
  end Main;
end Program;
