/* Own fixture read as PE metadata by the Rust test; CI does not launch it. */
__declspec(dllimport) unsigned ViFixtureAdd(unsigned left, unsigned right);

int main(void) {
    return ViFixtureAdd(19, 23) == 42 ? 0 : 1;
}
