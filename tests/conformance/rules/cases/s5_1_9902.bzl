//! case: s5_1_9902
//! doc: spec
//! section: 5.1
//! title: a class converts to the generic user interface it lists, at a parameter-return position
//! rule: a type to an interface it implements or conforms to
//! cites: 5.1, 14.2
//! expect: accept
//! issue: 10131
//! notes: Harvested from rev-c50 (#10131) (h14). 
module Conf;
// trace: B lists IBox<int> in its inheritance clause and declares Get(): int, so B conforms to IBox<int> (§14.2 rule 1); §5.1 lists a type to an interface it implements or conforms to as an implicit conversion; F binds the borrowed parameter b to an IBox<int> local and calls Get.

public interface IBox<T>
  method Get(): T;
end IBox;

public class B: IBox<int>
  public method Get(): int return 1; end Get;
end B;

public class C
  public static method F(b: B): int
    var i: IBox<int> := b;
    return i.Get();
  end F;
end C;
