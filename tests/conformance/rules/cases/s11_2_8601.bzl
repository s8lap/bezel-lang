//! case: s11_2_8601
//! doc: spec
//! section: 11.2
//! title: at a class substitution the implementation repeats the interface's owned marker
//! rule: for a slot whose declared type is a bare type parameter of the
//!   interface, the marker is read from the substituted signature, so at a value
//!   or runtime-managed implementing type a declared `owned` marker is erased by
//!   the substitution (§36.2) and the implementation is spelled without the
//!   marker (which the concrete type would reject). … At a class or interface
//!   substitution the marker has its ordinary transfer meaning.
//! cites: 11.2, 36.2
//! expect: run
//! output: 3
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p54_iface_class_marker_repeated.bezel.
//!   `I<Box>` substitutes a class type, so the marker is not erased and the
//!   implementation spells it; the call through the interface transfers the
//!   value and the implementation's body reads it.
module M;
public class Box
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Box;
public interface I<T>
  method Drop(owned x: T);
end I;
public class G: I<Box>
  public method Drop(owned x: Box)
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
