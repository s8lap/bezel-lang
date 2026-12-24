//! case: s11_2_8602
//! doc: spec
//! section: 11.2
//! title: at a class substitution the implementation may not drop the interface's owned marker
//! rule: for a slot whose declared type is a bare type parameter of the
//!   interface, the marker is read from the substituted signature, so at a value
//!   or runtime-managed implementing type a declared `owned` marker is erased by
//!   the substitution (§36.2) and the implementation is spelled without the
//!   marker (which the concrete type would reject). … At a class or interface
//!   substitution the marker has its ordinary transfer meaning.
//! cites: 11.2, 36.2
//! expect: reject
//! diagnostic: owned
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p53_iface_class_marker_kept.bezel
//!   — the must-still-refuse twin of s11_2_8601, the same program with the
//!   marker dropped from the implementation's parameter. `I<Box>` substitutes a
//!   class type, so the marker keeps its ordinary transfer meaning and the
//!   implementation that omits it does not match the interface member.
module M;
public class Box
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Box;
public interface I<T>
  method Drop(owned x: T);
end I;
public class G: I<Box>
  public method Drop(x: Box)
    Console.WriteLine(x.V);
  end Drop;
end G;
public class Program
  public static method Main(): int
    using var g := new G();
    var i: I<Box> := g;
    i.Drop(new Box(3));
    return 0;
  end Main;
end Program;
