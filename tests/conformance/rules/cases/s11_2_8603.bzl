//! case: s11_2_8603
//! doc: spec
//! section: 11.2
//! title: at a value substitution the interface's owned marker is erased and the implementation omits it
//! rule: for a slot whose declared type is a bare type parameter of the
//!   interface, the marker is read from the substituted signature, so at a value
//!   or runtime-managed implementing type a declared `owned` marker is erased by
//!   the substitution (§36.2) and the implementation is spelled without the
//!   marker (which the concrete type would reject).
//! cites: 11.2, 36.2
//! expect: run
//! output: 3
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p55_iface_value_marker_repeated.bezel
//!   — the admitting twin of s11_2_8604. `I<string>` substitutes a runtime-managed
//!   type, so the marker is erased and the implementation is spelled without it.
module M;
public interface I<T>
  method Drop(owned x: T);
end I;
public class G: I<string>
  public method Drop(x: string)
    Console.WriteLine(x.Length);
  end Drop;
end G;
public class Program
  public static method Main(): int
    using var g := new G();
    var i: I<string> := g;
    i.Drop("abc");
    return 0;
  end Main;
end Program;
