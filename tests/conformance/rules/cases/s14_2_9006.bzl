//! case: s14_2_9006
//! doc: spec
//! section: 14.2
//! title: extension block parameters take constraints from the block, not the class
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! cites: 14.2, 26.4
//! expect: reject
//! diagnostic: value
//! notes: Harvested from the rv-9982 review (probe c13).
module Conf;
public record P(Name: string, Age: int);
public interface INamed
  method Nm(): string;
end INamed;
public class KN: INamed
  public method Nm(): string => "kn";
end KN;
public record RN(Name: string): INamed
  public method Nm(): string => Name;
end RN;
public class Holder<A, B>(a: A) where A: B
  public property V: A := a;
end Holder;
extension Holder<B, A> where B: A where B: value
  public method Go(x: A): A => G.Id<A>(x);
end;
public class G
  public static method Id<T>(x: T): T where T: value => x;
end G;
public class Program
  public static method Main()
    using var k := new KN();
    var rn: RN := new RN("z");
    using var h := new Holder<RN, INamed>(rn);
    Console.WriteLine(h.Go(k).Nm());
  end Main;
end Program;
