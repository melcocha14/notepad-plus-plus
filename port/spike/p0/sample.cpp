// sample.cpp - C++ fixture for the P0 spike.
//
// The file carries keywords, types, strings, numbers and comments so that the Lexilla
// "cpp" lexer produces several distinct styles. The probe statement at the end of
// compute() is the one used by --self-test: its "return" keyword must end up with the C++
// instruction-word style (SCE_C_WORD).

#include <string>
#include <vector>

namespace spike {

// A line comment mentioning a keyword: return
class Widget
{
public:
	Widget() : _name("widget"), _count(0) {}

	const std::string& name() const
	{
		return _name;
	}

	int count() const
	{
		return _count;
	}

	void add(int delta)
	{
		_count += delta;
	}

private:
	std::string _name;
	int _count;
};

/*
 * A block comment with a number 1234 and a string "not a string".
 */
int compute(const std::vector<int>& values, double factor)
{
	int npp_probe_total = 0;
	for (int value : values)
	{
		if (value > 0)
			npp_probe_total += static_cast<int>(value * factor);
		else
			npp_probe_total -= 1;
	}
	return npp_probe_total;
}

}  // namespace spike

int main()
{
	spike::Widget widget;
	widget.add(3);

	const char* greeting = "hello";
	const double factor = 2.5;
	const int values[3] = {1, 2, 3};

	(void)greeting;
	(void)factor;
	(void)values;

	return widget.count() == 3 ? 0 : 1;
}
