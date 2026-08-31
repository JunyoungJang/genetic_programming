JAVAC   ?= javac
JAVA    ?= java
JAR     ?= jar
RELEASE ?= 17
JFLAGS  ?= --release $(RELEASE) -Xlint:all

BUILD_DIR     := build
CLASSES       := $(BUILD_DIR)/classes
TEST_CLASSES  := $(BUILD_DIR)/test-classes
JAR_FILE      := $(BUILD_DIR)/gp.jar

SRC      := $(shell find src -name '*.java')
TEST_SRC := $(shell find test -name '*.java')

.PHONY: all jar test run clean help

all: jar

jar: $(JAR_FILE)

$(JAR_FILE): $(SRC)
	@mkdir -p $(CLASSES)
	$(JAVAC) $(JFLAGS) -d $(CLASSES) $(SRC)
	$(JAR) --create --file $@ --main-class gp.GPEvolve -C $(CLASSES) .

$(TEST_CLASSES)/gp/GPTests.class: $(JAR_FILE) $(TEST_SRC)
	@mkdir -p $(TEST_CLASSES)
	$(JAVAC) $(JFLAGS) -cp $(CLASSES) -d $(TEST_CLASSES) $(TEST_SRC)

test: $(TEST_CLASSES)/gp/GPTests.class
	$(JAVA) -cp $(CLASSES):$(TEST_CLASSES) gp.GPTests

run: $(JAR_FILE)
	$(JAVA) -jar $(JAR_FILE) --runs 3 ../GP_C/data/quadratic.dat || test $$? -eq 2

clean:
	rm -rf $(BUILD_DIR)

help:
	@echo "make          build build/gp.jar"
	@echo "make test     build and run the unit tests"
	@echo "make run      solve the bundled quadratic dataset"
	@echo "make clean    remove build artefacts"
