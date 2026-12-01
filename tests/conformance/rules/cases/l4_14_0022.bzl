//! case: l4_14_0022
//! doc: stdlib
//! section: 4.14
//! title: assigning a ReadOnlySpan's IsEmpty to its own negation is rejected
//! rule: public property IsEmpty: bool => Length = 0;
//! cites: 4.14, 23.2, 17.6
//! expect: reject
//! diagnostic: IsEmpty
//! notes: Companion of l4_14_0021 for the other view type, from the #9465 review (rev-m05m08; the probe
//!   r04_compound_and used `&=`, which is itself invalid on bool, so this case uses a plain `:=`).
//!   ReadOnlySpan<T>.IsEmpty is declared with the same expression-bodied shape, hence no setter (23.2).
//!   The write is the only error ground: the read of the same property on the right is legal (l4_14_0023).
module Conf;

public class Program
  private static method Flip(s: ReadOnlySpan<byte>)
    s.IsEmpty := not s.IsEmpty;
  end Flip;

  public static method Main()
    using var b := new OwningBuffer<byte>(4);
    Flip(b.AsReadOnlySpan());
  end Main;
end Program;
