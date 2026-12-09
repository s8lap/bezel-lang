module Lib;
public class Cmp<T> where T: IComparable<T>
  public method Id(): int
    return 1;
  end Id;
end Cmp;
public class AtInt<T> where T: IComparable<int>
end AtInt;
public class Two<T, U> where T: IComparable<U>
end Two;
public static class H
  public static method Lt<T>(a: T, b: T): bool where T: IComparable<T>
    return a.CompareTo(b) < 0;
  end Lt;
  public static method AtI<S>(a: S): int where S: IComparable<int>
    return 11;
  end AtI;
  public static method TwoM<T, U>(a: T, b: U): int where T: IComparable<U>
    return 13;
  end TwoM;
end H;
